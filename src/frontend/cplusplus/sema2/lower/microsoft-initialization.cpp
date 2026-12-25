/*
 * microsoft-initialization.cpp: how Microsoft's run-time library initializes
 * and destroys variables of static and thread storage duration
 * ([basic.start.dynamic], [basic.start.term]; doc/SPEC-msvc-mangling.md,
 * [msvc.initializer]).  Each variable's initializer is a function whose
 * address is in a section the library walks: .CRT$XCU before main, .CRT$XDU
 * when a thread starts.  Its destructor is run by a function of its own that
 * atexit, or __tlregdtor for a thread's, is given.
 */
#include "lowering.h"
#include "microsoft-mangling.h"
#include "symbol-name.h"
#include "../context/expression-nodes.h"

#include "frontend/cplusplus/print.h"

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using BlockLabel = codegen::gen::Label;
using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* `d.object` destroyed at exit, or at its thread's, by a function `name` */
void Lowering::destroy_at_exit(ArrayDestroyer d, const OwnedBuffer &name,
                               FunctionBuilder &b)
{
    if (trivially_destructible(d.type))
        return;
    d.symbol = back_end.defined_function(name.data(), name.size(), true);
    array_destroyers.append(d);
    Value function = b.symbol_address(d.symbol.reference());
    const char *registers = "atexit";
    if (d.thread)
        registers = "__tlregdtor";
    runtime_call(registers, {&function, 1}, Scalar::I32, false, b);
}

/* `v`'s initializer; of one that other units define too (`shared`), one of
   theirs */
Symbol Lowering::microsoft_initializer(Variable v, bool shared)
{
    OwnedBuffer name;
    MicrosoftMangler(context, name.get()).initializer_symbol(v, false);
    if (shared)
        return back_end.inline_function(name.data(), name.size());
    return back_end.defined_function(name.data(), name.size(), true);
}

void Lowering::linker_option(std::string_view option)
{
    OwnedBuffer text;
    print(text.get(),
          "\t.section\t.drectve,\"yni\"\n\t.ascii\t\" /include:", option,
          "\"\n\t.text\n");
    back_end.file_assembly({text.data(), static_cast<uint32_t>(text.size())});
}

/* [basic.start.dynamic]/2, /3: the initializers in the order of the
   definitions, which the linker keeps of an object's sections.  An inline
   variable's or a specialization's is dropped with the variable where
   another unit's is kept, so it needs no guard */
void Lowering::initializer_tables()
{
    OwnedArray<Symbol> together;
    std::array<char, 24> section{};
    bool threads = false;
    for (const DynamicInitializer &d : dynamic_initializers) {
        if (!d.function)
            continue;
        std::array<char, 24> its{".CRT$XCU"};
        if (d.thread)
            its = {".CRT$XDU"};
        else if (uint16_t priority = asked_of(d.of).init_priority)
            (void)snprintf(its.data(), its.size(), ".CRT$XCT%05u",
                           static_cast<unsigned>(priority));
        threads = threads || d.thread;
        if (d.guarded || its != section) {
            initializer_table(section.data(), together, none_value);
            together.clear();
            section = its;
        }
        together.append(*d.function);
        if (!d.guarded)
            continue;
        back_end.keep(d.object);
        initializer_table(section.data(), together, d.of);
        together.clear();
    }
    initializer_table(section.data(), together, none_value);
    /* (the function that walks the threads' table) */
    if (threads)
        linker_option("__dyn_tls_init");
}

/* the addresses of `functions` in `section`; `with` a variable, kept or
   dropped as it is, and its unit's is kept though nothing refers to it */
void Lowering::initializer_table(const char *section,
                                 const OwnedArray<Symbol> &functions,
                                 Optional<Variable> with)
{
    if (functions.empty())
        return;
    ObjectData data(8 * functions.size());
    for (uint32_t i = 0; i < functions.size(); i++)
        data.store_address(8 * i, functions[i]);
    OwnedBuffer name;
    print(name.get(), "initializers$", initializer_table_count++);
    Symbol made = back_end.defined_data(name, data, 8, ObjectLinkage::Internal);
    back_end.keep(made);
    back_end.section(made, section, strlen(section));
    if (!with)
        return;
    OwnedBuffer variable;
    SymbolName(context, variable.get()).symbol(*with);
    back_end.in_group(made, variable.data(), variable.size());
    linker_option({variable.data(), variable.size()});
}

/* [basic.stc.thread]/2: before a use of a variable that code initializes: a
   thread older than this module has not walked the module's table */
void Lowering::initialize_thread_on_demand(FunctionBuilder &b)
{
    constexpr std::string_view name = "__tls_guard";
    if (!on_demand_guard)
        on_demand_guard =
            back_end.declared_bytes(name.data(), name.size(), 1, 1, true);
    BlockLabel unmade = b.label();
    BlockLabel done_ = b.label();
    Value guard = back_end.thread_address(*on_demand_guard, false, b);
    b.branch_if(b.load({.address = guard, .scalar = Scalar::U8, .align = 1}),
                done_, unmade);
    b.place(unmade);
    runtime_call("__dyn_tls_on_demand_init", {}, none_value, false, b);
    b.branch(done_);
    b.place(done_);
}

/* `v`, a thread_local variable of a block, has a bit in its function's
   guard */
bool Lowering::guarded_by_thread(Variable v)
{
    if (!v.is_thread_local())
        return false;
    if (destroyed_at_exit(v))
        return true;
    if (constant_object(v))
        return false;
    if (v.initializer())
        return true;
    return initialization
               .initialize_variable(v,
                                    Expression(new (context) ValueInitialized(
                                        v.where(), v.type())),
                                    true)
               .status != EvaluationStatus::Value;
}

/* [msvc.name]: the guard of `v` and its bit there, which the units that
   share the function agree on.  False: refused */
bool Lowering::thread_guard(Variable v, bool shared, ObjectLinkage linkage,
                            StaticLocal &local)
{
    uint32_t number = 0;
    Variable first = v;
    bool counted = false;
    for (Variable other : context.block_statics(v)) {
        if (!guarded_by_thread(other))
            continue;
        if (!number)
            first = other;
        counted = other == v;
        if (counted)
            break;
        number++;
    }
    constexpr uint32_t bits = 32;
    if (!counted || (shared && number >= bits)) {
        refuse(v.where(), "stmt.dcl",
               "a function with this many initialized thread_local variables "
               "by Microsoft's ABI");
        return false;
    }
    local.bit = 1U << (number % bits);
    for (const ThreadGuard &made : thread_guards)
        if (made.first == first && made.number == number / bits) {
            local.guard = made.symbol;
            return true;
        }
    OwnedBuffer name;
    MicrosoftMangler(context, name.get())
        .thread_guard(first, number / bits, shared);
    local.guard =
        back_end.object(name.data(), name.size(), 4, 4, false, linkage);
    thread_guards.append(
        {.first = first, .number = number / bits, .symbol = local.guard});
    return true;
}

/* [impl.clang], Microsoft's: a guard no later than the thread's epoch is of
   an object made; else the run-time library waits or gives it the value -1,
   and this thread makes the object */
void Lowering::microsoft_guard_acquire(Value guard, BlockLabel mine,
                                       BlockLabel made, FunctionBuilder &b)
{
    constexpr std::string_view name = "_Init_thread_epoch";
    if (!initialization_epoch)
        initialization_epoch =
            back_end.declared_bytes(name.data(), name.size(), 4, 4, true);
    const codegen::gen::Place seen = {
        .address = guard, .scalar = Scalar::I32, .align = 4};
    Value epoch = b.load(
        {.address = back_end.thread_address(*initialization_epoch, false, b),
         .scalar = Scalar::I32,
         .align = 4});
    BlockLabel unmade = b.label();
    b.branch_if(
        b.compare(codegen::gen::Compare::Gt, b.atomic_load(seen), epoch, true),
        unmade, made);
    b.place(unmade);
    runtime_call("_Init_thread_header", {&guard, 1}, none_value, false, b);
    b.branch_if(b.compare(codegen::gen::Compare::Eq, b.atomic_load(seen),
                          b.integer(vir::Type::I32, -1), false),
                mine, made);
}

} // namespace cplusplus::sema2
