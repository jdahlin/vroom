/*
 * static-storage.cpp: [basic.start] variables of static storage duration:
 * their objects' bytes where the initializer is constant
 * ([basic.start.static]), else a function that initializes them before
 * main ([basic.start.dynamic]) or where control first passes through their
 * declaration ([stmt.dcl]/3), and their destruction at exit
 * ([basic.start.term]).  Ported from emit/static-storage.cpp,
 * emit/constant-data.cpp and vir-build/declarations.cpp.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module cplusplus;

import :internal;
import :lower;
import :model;
import :context;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [impl.clang]: ?$RT, the number of the temporary from 1, @ and the symbol
   of the variable `name` */
static void microsoft_temporary_name(const OwnedBuffer &name, uint32_t number,
                                     common::Buffer *out)
{
    std::string_view variable{name.data(), name.size()};
    if (variable.starts_with('?'))
        variable.remove_prefix(1);
    print(out, "?$RT", number + 1, "@", variable);
}

/* the name of the next temporary of the static being initialized: _ZGR,
   the variable's name and _ ([abi:mangling-special-ctor-dtor]) */
const OwnedBuffer &Lowering::temporary_name()
{
    static_temporary_name.clear();
    common::Buffer *out = static_temporary_name.get();
    const OwnedBuffer &name = *naming;
    if (context.microsoft_layout()) {
        microsoft_temporary_name(name, naming_count++, out);
        return static_temporary_name;
    }
    common::buffer_string_append(out, "_ZGR");
    size_t skip = 0;
    if (name.size() > 2 && !memcmp(name.data(), "_Z", 2))
        skip = 2;
    if (!skip) {
        std::array<char, 16> length{};
        int n = snprintf(length.data(), length.size(), "%zu", name.size());
        common::buffer_append(out, length.data(), static_cast<size_t>(n));
    }
    common::buffer_append(out, name.data() + skip, name.size() - skip);
    /* <seq-id>: none, 0, 1, ... in base 36 */
    uint32_t k = naming_count++;
    if (k) {
        std::array<char, 8> digits{};
        uint32_t n = 0;
        uint32_t rest = k - 1;
        do {
            digits[n++] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[rest % 36];
            rest /= 36;
        } while (rest);
        while (n)
            common::buffer_append(out, &digits[--n], 1);
    }
    common::buffer_string_append(out, "_");
    return static_temporary_name;
}

/* -fno-use-cxa-atexit: a destructor is registered with atexit, which tells it
   nothing.  A thread's has __cxa_thread_atexit alone */
bool Lowering::at_exit_alone(bool thread) const
{
    return !thread && !context.exit_destructors_by_library();
}

/* [impl.clang]: the function that destroys the object `name` for atexit */
static void exit_symbol(const OwnedBuffer &name, OwnedBuffer &symbol)
{
    common::buffer_string_append(symbol.get(), "__dtor_");
    common::buffer_append(symbol.get(), name.data(), name.size());
}

/* [class.temporary]/6: a temporary a reference of static storage duration
   extends, initialized by code: its object, destroyed at exit */
Value Lowering::static_temporary(Expression materialized, FunctionBuilder &b)
{
    Type type = materialized.type();
    ObjectLayout layout = *context.layout(type);
    const OwnedBuffer &name = temporary_name();
    Symbol object = back_end.object(name.data(), name.size(), layout.size,
                                    layout.alignment, false, naming_linkage);
    Value at = static_address(object, naming_linkage, b);
    /* (the initialization may name another) */
    OwnedBuffer exit;
    if (context.microsoft_layout())
        MicrosoftMangler(context, exit.get())
            .temporary_exit_symbol({name.data(), name.size()});
    initialize(type, materialized.operand(), at, true, b);
    const bool per_thread = is_per_thread(naming_linkage);
    if (!context.microsoft_layout() && at_exit_alone(per_thread))
        exit_symbol(name, exit);
    if (exit.size())
        destroy_at_exit({.symbol = object,
                         .type = type,
                         .at = materialized.where(),
                         .object = object,
                         .thread = per_thread},
                        exit, b);
    else
        register_destruction(type, materialized.where(), at, per_thread, b);
    return at;
}

/* HACK: a static variable of a function that one of several processes has */
static bool local_of_split(Variable local)
{
    for (Optional<Scope> s = local.scope(); s; s = s->enclosing())
        if (auto f = s->function())
            return hack_split(f->index().hashed());
    return false;
}

static ObjectLinkage name_linkage(const Context &context, Variable v)
{
    if (has_local_symbol(v) && !(hack_lowerers > 1 && v.scope().is_block() && local_of_split(v)) && !(hack_parts && !v.scope().is_block() && !v.specialization() && !v.instantiated_from()))
        return ObjectLinkage::Internal;
    /* [temp.explicit]/2 */
    if (v.explicitly() == Explicitly::Instantiated)
        return ObjectLinkage::Instantiated;
    /* ([abi:vague]: a variable template's implicit specialization, a class
       template's static data member, in each unit that uses it) */
    /* [dcl.constexpr]/1: "A function or static data member declared with the
       constexpr or consteval specifier is implicitly an inline function or
       variable" (since C++17; before, one its class alone declares is made
       where it is used too, and its definition outside is this unit's) */
    bool member = v.scope().owner() && v.scope().owner()->as_class() &&
                  !v.is_initialized_outside() &&
                  (context.has(LanguageFeature::InlineVariables) ||
                   !v.is_defined_outside());
    if (v.is_inline() ||
        (v.explicitly() == Explicitly::No &&
         (v.specialization() || v.instantiated_from())) ||
        (member && v.is_constexpr()))
        return ObjectLinkage::Vague;
    return ObjectLinkage::External;
}

ObjectLinkage Lowering::object_linkage(Variable v) const
{
    if (v.is_thread_local())
        return per_thread(name_linkage(context, v));
    return name_linkage(context, v);
}

/* [basic.start.term]/1: an object of static storage duration with a
   destructor run at exit ([ext:gnu_attributes]: none so marked) */
bool Lowering::destroyed_at_exit(Variable v)
{
    return !trivially_destructible(v.type()) && !v.is_constexpr() &&
           !asked_of(v).asks(SymbolRequest::NoDestroy);
}

/* (a class with a destructor to run gets only the warnings of that; a
   thread's variable, a template's and those of its functions none; a block
   variable's initialization is no global constructor) */
void Lowering::warn_static_storage(Variable v, bool dynamic)
{
    if (v.is_thread_local() || v.specialization() || v.instantiated_from())
        return;
    bool in_block = v.scope().kind() == ScopeKind::Block;
    if (in_block && lowered &&
        (lowered->specialization() || lowered->instantiated_from()))
        return;
    if (destroyed_at_exit(v)) {
        context.optional_warning(v.where(), "exit-time-destructors",
                                 "declaration requires an exit-time "
                                 "destructor");
        if (!in_block)
            context.optional_warning(v.where(), "global-constructors",
                                     "declaration requires a global "
                                     "destructor");
    } else if (dynamic && !in_block) {
        context.optional_warning(v.where(), "global-constructors",
                                 "declaration requires a global constructor");
    }
}

/* [basic.start.static]/1: a namespace-scope variable or static data member
   defined here */
void Lowering::variable(Variable v)
{
    /* an object whose initialization and destruction are nothing's at run
       time, inline or implicitly instantiated: made where one is needed
       (variable_symbol); one of internal linkage is dropped by the back
       end when nothing names it */
    bool constant =
        v.is_constexpr() || (v.constant_state() == ConstantState::Constant &&
                             trivially_destructible(v.type()));
    ObjectLinkage linkage = object_linkage(v);
    /* (whether nothing read it yet or something did: the answer is the
       initializer's, not that of what the unit happened to evaluate) */
    if (!constant && is_vague(linkage) && v.is_defined() &&
        v.constant_state() == ConstantState::Unknown) {
        /* (a question of the lowering's: what answering it reads, the
           unit does not depend on) */
        context.aside(true);
        constant = constant_object(v);
        context.aside(false);
    }
    /* ([impl.clang]: an inline static data member declared at namespace
       scope, too ([depr.static.constexpr]), is an object of every unit
       with that declaration) */
    bool outside = v.is_defined_outside() && !v.instantiated_from();
    bool used = asked_of(v).used;
    if (constant && !used && !outside && is_vague(linkage))
        return;
    /* [dcl.pre]/11: an extern declaration defines nothing (its symbol is
       made when it is read) */
    if (!v.is_defined() || v.binding() || symbols[v.index()] ||
        context.is_imported(v))
        return;
    /* (one of this unit alone gets its object where it is used, unless
       making it runs code) */
    if (defined_elsewhere(v))
        return;
    if (!used && has_local_symbol(v) && !outside && !hack_parts) {
        if (constant_object(v))
            return;
        if (initialized_without_effects(v)) {
            warn_static_storage(v, true);
            warned_static_storage.insert(v.index());
            return;
        }
    }
    namespace_object(v);
    auto made = symbols[v.index()];
    if (!made || !outside || !constant)
        return;
    if (linkage == ObjectLinkage::Vague)
        back_end.keep(*made);
    else if (has_local_symbol(v))
        back_end.named(*made);
}

/* `v`'s object needs no code run at start or exit */
bool Lowering::constant_object(Variable v)
{
    if (v.constant_state() == ConstantState::Constant)
        return true;
    if (!trivially_destructible(v.type()))
        return false;
    auto initializer = v.initializer();
    if (!initializer)
        return trivially_default_constructible(v.type());
    return constant(*initializer) ||
           initialization.initialize_variable(v, *initializer).status ==
               EvaluationStatus::Value;
}

/* `v`'s initialization at run time does nothing but give its value */
bool Lowering::initialized_without_effects(Variable v)
{
    if (!trivially_destructible(v.type()) || !v.initializer())
        return false;
    /* (one that folds is data, and its value known where it is read) */
    StaticBytes folded;
    if (!v.type().as_reference() &&
        conditions.static_data(*v.initializer(), v.type(), folded))
        return false;
    OperandEffects effects = temporary_effects(*v.initializer());
    return !effects.side_effects && !effects.calls;
}

/* `v`'s initialization, or its destruction, runs code that does something */
bool Lowering::initialized_with_effects(Variable v)
{
    if (v.is_constexpr() && trivially_destructible(v.type()))
        return false;
    if (!trivially_destructible(v.type()))
        return true;
    if (!v.initializer() || constant_object(v))
        return false;
    OperandEffects effects = temporary_effects(*v.initializer());
    return effects.side_effects || effects.calls;
}

/* its definition is another module unit's, and is no inline variable's or
   implicit instantiation's */
bool Lowering::defined_elsewhere(Variable v)
{
    if (hack_parts) {
        if (hack_part == 0 || v.scope().is_block() || v.specialization() || v.instantiated_from())
            return false;
        ObjectLinkage l = object_linkage(v);
        return l == ObjectLinkage::External || l == ObjectLinkage::ExternalThread;
    }
    if (!context.is_other_units(v) || has_local_symbol(v))
        return false;
    ObjectLinkage linkage = object_linkage(v);
    return !is_vague(linkage) || v.explicitly() == Explicitly::Instantiated;
}

/* the object of `v`, and its initialization or destruction by the code
   that runs before main when it has one */
void Lowering::namespace_object(Variable v)
{
    /* (its initializer would be lost without a word) */
    if (v.specialization() && v.instantiation() == Instantiation::Used &&
        !v.initializer()) {
        refuse(v.where(), "temp.inst",
               "a use of this variable template specialization");
        return;
    }
    context.uses(v);
    context.uses_definition(v.definition_where());
    OwnedBuffer name;
    SymbolName(context, name.get()).symbol(v);
    ObjectLinkage linkage = object_linkage(v);
    /* [impl.clang]: Apple's object is the unit's own: other units reach it
       by its wrapper only, which has the variable's linkage */
    ObjectLinkage of_object = linkage;
    if (back_end.hides_thread_objects() &&
        linkage == ObjectLinkage::ExternalThread &&
        v.thread_storage() == ThreadStorage::Dynamic && !v.is_constinit())
        of_object = ObjectLinkage::InternalThread;
    StaticInitialization made = static_object(v, name, of_object);
    if (made == StaticInitialization::Refused)
        return;
    symbol_attributes(v, *symbols[v.index()]);
    bool dynamic = made == StaticInitialization::Dynamic;
    bool by_code = dynamic || destroyed_at_exit(v);
    if (v.is_thread_local() && !declare_thread_variable(v, linkage, by_code))
        return;
    if (!by_code)
        return;
    if (!v.is_thread_local() &&
        context.layout_pragmas(v.where()).initializer_segment) {
        context.not_yet(v.where(), "cpp.pragma",
                        "a variable that code initializes after #pragma "
                        "init_seg");
        failed = true;
        return;
    }
    if (!warned_static_storage.contains(v.index()))
        warn_static_storage(v, dynamic);
    dynamic_initializers.append(
        {.of = v,
         .object = *symbols[v.index()],
         .initialize = dynamic,
         .guarded = is_vague(linkage) ||
                    linkage == ObjectLinkage::Instantiated ||
                    linkage == ObjectLinkage::InstantiatedThread ||
                    (context.microsoft_layout() && asked_of(v).selectany),
         .thread = is_per_thread(linkage)});
}

/* [impl.clang]: `prefix`, the next ones `prefix`.N, N counting the names
   made so of every prefix */
Symbol Lowering::generated_function(const char *prefix, bool &made)
{
    std::array<char, 64> name{};
    int length = 0;
    if (made)
        length = snprintf(name.data(), name.size(), "%s.%u", prefix,
                          ++renamed_functions);
    else
        length = snprintf(name.data(), name.size(), "%s", prefix);
    made = true;
    return back_end.defined_function(name.data(), static_cast<size_t>(length),
                                     true);
}

/* [basic.start.term]/3, [abi:dso-dtor]: the object of type `type` at `at`
   destroyed at exit: __cxa_atexit(destructor, object, &__dso_handle); a
   thread's (/2), at the thread's: __cxa_thread_atexit, of the same
   parameters */
void Lowering::register_destruction(Type type, Location where, Value at,
                                    bool thread, FunctionBuilder &b)
{
    if (trivially_destructible(type))
        return;
    if (thread && !back_end.thread_runtime()) {
        refuse(where, "basic.stc.thread",
               "the destruction of a thread_local variable on this target");
        return;
    }
    Symbol destructor;
    /* (WebAssembly checks a called function's type, and a destructor there
       returns its object: clang's function for an array's, for all) */
    bool by_function =
        vir::target_is_wasm(back_end.target()) && structor_returns_object(true);
    if (auto c = type.as_class(); c && !by_function) {
        destructor = destructor_symbol(*c, true);
    } else {
        /* [impl.clang] __cxx_global_array_dtor: the elements' */
        destructor =
            generated_function("__cxx_global_array_dtor", array_destructors);
        array_destroyers.append(
            {.symbol = destructor, .type = type, .at = where});
    }
    if (!dso_handle)
        dso_handle = back_end.declared_object("__dso_handle", 12, Scalar::Ptr);
    std::array<Value, 3> arguments = {
        b.symbol_address(destructor.reference()), at,
        b.symbol_address(dso_handle->reference())};
    const char *function = "__cxa_atexit";
    if (thread)
        function = back_end.thread_exit_function();
    runtime_call(function, {arguments.data(), 3}, Scalar::I32, false, b);
}

/* the function of an array's destruction, given to __cxa_atexit, or of any
   `object`'s, given to Microsoft's atexit */
void Lowering::array_destroyer(const ArrayDestroyer &d)
{
    begin_function(d.symbol, false);
    AbiSignature abi;
    if (!d.object)
        abi_signature({.member = true}, abi);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, abi.signature);
    if (!d.object)
        destroy(d.type, b.parameter(object_group, Scalar::Ptr), b);
    else if (d.thread)
        destroy(d.type, back_end.thread_address(*d.object, true, b), b);
    else
        destroy(d.type, b.symbol_address(d.object->reference()), b);
    (void)finish_void_body(d.at, built, b);
}

/* the object of `v` initialized and its destruction registered */
void Lowering::initialize_static(Variable v, Symbol object, bool initialize_it,
                                 FunctionBuilder &b)
{
    Value at = b.symbol_address(object.reference());
    if (v.is_thread_local())
        at = back_end.thread_address(object, true, b);
    if (initialize_it) {
        uint32_t mark = live.size();
        if (auto initializer = v.initializer())
            initialize(v.type(), *initializer, at, true, b);
        else
            default_initialize(v.type(), at, b);
        end_full_expression(mark, b);
    }
    if (asked_of(v).asks(SymbolRequest::NoDestroy))
        return;
    OwnedBuffer exit;
    if (context.microsoft_layout()) {
        MicrosoftMangler(context, exit.get()).initializer_symbol(v, true);
    } else if (at_exit_alone(v.is_thread_local())) {
        exit_symbol(*naming, exit);
    } else {
        register_destruction(v.type(), v.where(), at, v.is_thread_local(), b);
        return;
    }
    destroy_at_exit({.symbol = object,
                     .type = v.type(),
                     .at = v.where(),
                     .object = object,
                     .thread = v.is_thread_local()},
                    exit, b);
}

/* [abi:guards]: `v`'s guard variable, of `v`'s visibility:
   another module's guard would keep this one's from its initialization */
Symbol Lowering::guard_variable(Variable v, const OwnedBuffer &name,
                                ObjectLinkage linkage)
{
    OwnedBuffer guard;
    if (context.microsoft_layout()) {
        MicrosoftMangler(context, guard.get())
            .static_guard(v, context.static_guard_number(v));
        return back_end.object(guard.data(), guard.size(), 4, 4, false,
                               linkage);
    }
    common::buffer_string_append(guard.get(), "_ZGV");
    size_t skip = 0;
    if (name.size() > 2 && !memcmp(name.data(), "_Z", 2))
        skip = 2;
    if (!skip) {
        std::array<char, 16> length{};
        int n = snprintf(length.data(), length.size(), "%zu", name.size());
        common::buffer_append(guard.get(), length.data(),
                              static_cast<size_t>(n));
    }
    common::buffer_append(guard.get(), name.data() + skip, name.size() - skip);
    /* ([impl.clang]: size_t's bytes on WebAssembly) */
    uint32_t guard_bytes = 8;
    if (vir::target_is_wasm(back_end.target()))
        guard_bytes = word_bytes();
    Symbol made = back_end.object(guard.data(), guard.size(), guard_bytes,
                                  guard_bytes, false, linkage);
    if (!visibilities.all_default() && !has_local_symbol(v))
        give_visibility(made, visibilities.of_entity(v, asked_of(v)));
    return made;
}

static bool instantiated(Variable v)
{
    return v.explicitly() == Explicitly::No &&
           (v.specialization() || v.instantiated_from());
}

/* the function that initializes `v`, where its definition is (a
   specialization's: after the unit's own functions) */
void Lowering::initialize_dynamically(Variable v)
{
    if (instantiated(v))
        return;
    while (first_not_lowered < dynamic_initializers.size() &&
           (dynamic_initializers[first_not_lowered].lowered ||
            instantiated(dynamic_initializers[first_not_lowered].of)))
        first_not_lowered++;
    for (uint32_t i = first_not_lowered; i < dynamic_initializers.size(); i++) {
        const DynamicInitializer &d = dynamic_initializers[i];
        if (d.of == v && !d.lowered) {
            dynamic_initializer(i);
            return;
        }
    }
}

void Lowering::dynamic_initializer(uint32_t i)
{
    /* (a copy: the code may name another variable, which appends) */
    DynamicInitializer d = dynamic_initializers[i];
    dynamic_initializers[i].lowered = true;
    bool microsoft = context.microsoft_layout();
    Symbol symbol;
    if (microsoft)
        symbol = microsoft_initializer(d.of, d.guarded);
    else
        symbol =
            generated_function("__cxx_global_var_init", variable_initializers);
    vir::Function built{};
    codegen::gen::Signature own;
    begin_function(symbol, false);
    FunctionBuilder b = body_builder(built, own);
    debug.place(d.of.definition_where(), b);
    OwnedBuffer own_name;
    SymbolName(context, own_name.get()).symbol(d.of);
    Restore<Optional<const OwnedBuffer &>> named(naming);
    Restore<uint32_t> counted(naming_count, 0);
    naming = own_name;
    Restore<ObjectLinkage> linked(naming_linkage, ObjectLinkage::Internal);
    if (d.guarded)
        naming_linkage = object_linkage(d.of);
    else if (d.thread)
        naming_linkage = per_thread(naming_linkage);
    /* [basic.start.dynamic]/1: an inline variable's or a
       specialization's, once in the program ([abi:guards]; Microsoft's
       has no guard: initializer_tables()) */
    if (d.guarded && !microsoft) {
        Symbol guarding = guard_variable(d.of, own_name, naming_linkage);
        if (back_end.elf()) {
            back_end.in_group(guarding, own_name.data(), own_name.size());
            /* the linker keeps one unit's group, for all of them: with the
               variable in it, also when nothing here uses it */
            back_end.keep(d.object);
        }
        Value guard = static_address(guarding, naming_linkage, b);
        const codegen::gen::Place first = {
            .address = guard, .scalar = Scalar::U8, .align = 8};
        BlockLabel done_ = b.label();
        BlockLabel mine = b.label();
        b.branch_if(b.load(first), done_, mine);
        b.place(mine);
        b.store(first, b.integer(vir::Type::I32, 1));
        initialize_static(d.of, d.object, d.initialize, b);
        b.branch(done_);
        b.place(done_);
    } else {
        initialize_static(d.of, d.object, d.initialize, b);
    }
    if (!finish_void_body(d.of.where(), built, b))
        return;
    dynamic_initializers[i].code = symbol;
    /* [impl.clang]: a guarded one is in the group of its variable, run at
       the start by an entry there: the linker keeps one unit's */
    if (d.guarded && !d.thread && back_end.elf()) {
        back_end.in_group(symbol, own_name.data(), own_name.size());
        back_end.run_at(symbol, true, false, 0);
        return;
    }
    /* [basic.start.dynamic]/1: a specialization's "is unordered"; [impl.clang]:
       an entry of its own (a static variable template's) */
    if (back_end.elf() && runs_by_itself(d)) {
        back_end.run_at(symbol, true, false, 0);
        return;
    }
    dynamic_initializers[i].function = symbol;
}

/* a template's: "unordered" ([basic.start.dynamic]/1) */
static bool unordered(Variable v)
{
    return v.explicitly() != Explicitly::Specialized &&
           (v.specialization() || v.instantiated_from());
}

/* [impl.clang]: an entry of its own, before the unit's own variables */
bool Lowering::runs_by_itself(const DynamicInitializer &d)
{
    return !d.thread &&
           (d.guarded || (unordered(d.of) && !asked_of(d.of).init_priority));
}

/* An ELF object's initializers that run by themselves, in front of the others:
   in the order they were lowered in, which is that of the definitions but for
   the implicit instantiations' ([basic.start.dynamic]/3).  Another's: all in
   the order of the definitions.  A template's are unordered; [impl.clang]: one
   runs after those that its initializer uses, itself or by the functions it
   calls, and programs rely on it.  (What is reached by a virtual function
   alone is not seen.) */
void Lowering::order_of_initializers()
{
    OwnedArray<DynamicInitializer> found;
    unordered_map<uint32_t, uint32_t> by_object;
    for (const DynamicInitializer &d : dynamic_initializers) {
        /* (refused: no object is made) */
        if (!d.code)
            return;
        if (runs_by_itself(d) && unordered(d.of))
            by_object[d.object.reference()] = found.size();
        found.append(d);
    }
    if (by_object.empty())
        return;
    dynamic_initializers.clear();
    OwnedArray<Symbol> order;
    OwnedArray<uint8_t> placed;
    placed.resize_zeroed(found.size());
    auto place = [&](uint32_t i) {
        if (placed[i])
            return;
        placed[i] = 1;
        dynamic_initializers.append(found[i]);
        if (runs_by_itself(found[i]))
            order.append(*found[i].code);
    };
    /* a depth-first walk of what the code names; `initializer`: to be placed
       once everything above it on the stack is done */
    struct Step {
        Symbol symbol;
        Optional<uint32_t> initializer;
    };
    OwnedArray<Step> stack;
    unordered_set<uint32_t> seen;
    auto walk = [&](uint32_t root) {
        stack.append({.symbol = *found[root].code, .initializer = root});
        stack.append({.symbol = *found[root].code, .initializer = none_value});
        while (!stack.empty()) {
            Step step = stack.back();
            stack.truncate(stack.size() - 1);
            if (step.initializer) {
                place(*step.initializer);
                continue;
            }
            if (!seen.insert(step.symbol.reference()).second)
                continue;
            auto object = by_object.find(step.symbol.reference());
            if (object != by_object.end()) {
                Symbol code = *found[object->second].code;
                /* (one being walked is placed by its own step) */
                if (seen.contains(code.reference()))
                    continue;
                stack.append({.symbol = code, .initializer = object->second});
                stack.append({.symbol = code, .initializer = none_value});
                continue;
            }
            uint32_t first = stack.size();
            for (Symbol named : back_end.names_in(step.symbol))
                stack.append({.symbol = named, .initializer = none_value});
            std::reverse(stack.begin() + first, stack.end());
        }
    };
    OwnedArray<uint32_t> roots;
    for (uint32_t i = 0; i < found.size(); i++)
        if (runs_by_itself(found[i]) || !back_end.elf())
            roots.append(i);
    /* (a symbol made later has a greater number) */
    if (back_end.elf())
        std::sort(roots.begin(), roots.end(), [&](uint32_t x, uint32_t y) {
            return found[x].code->reference() < found[y].code->reference();
        });
    for (uint32_t root : roots) {
        if (found[root].thread)
            place(root);
        else
            walk(root);
    }
    for (uint32_t i = 0; i < found.size(); i++)
        place(i);
    if (back_end.elf())
        back_end.run_in_order(order);
}

/* [basic.start.dynamic]/2: "the initialization of ... variables with
   ordered initialization is sequenced before ... the variables defined
   later in the translation unit"; [impl.clang] a __cxx_global_var_init
   each, called in order by _GLOBAL__sub_I_<the source file's name>, which
   .init_array runs before main (/5 allows it) */
void Lowering::dynamic_initialization(const char *main_path)
{
    codegen::gen::Signature signature;
    OwnedArray<Symbol> calls;
    /* [basic.start.dynamic]/3: in the order of the definitions (a
       namespace's members are visited together) */
    std::sort(dynamic_initializers.begin(), dynamic_initializers.end(),
              [&](const DynamicInitializer &x, const DynamicInitializer &y) {
                  return context.precedes(x.of.definition_where(),
                                          y.of.definition_where());
              });
    /* [ext:gnu_attributes]: a smaller priority first, before those
       without one */
    OwnedArray<PrioritizedCall> prioritized;
    for (uint32_t i = 0; i < dynamic_initializers.size(); i++)
        if (!dynamic_initializers[i].lowered)
            dynamic_initializer(i);
    order_of_initializers();
    /* (a module unit's too, [impl.clang]: no importer calls its initializer) */
    if (context.microsoft_layout()) {
        initializer_tables();
        return;
    }
    for (const DynamicInitializer &d : dynamic_initializers) {
        if (!d.function || d.thread)
            continue;
        uint16_t priority = asked_of(d.of).init_priority;
        if (priority)
            prioritized.append({.priority = priority, .call = *d.function});
        else
            calls.append(*d.function);
    }
    initialize_by_priority(prioritized);
    if (context.has_module_initializer()) {
        module_initializer(calls);
        return;
    }
    if (calls.empty() && !imports_initialized_units())
        return;
    OwnedBuffer name;
    common::buffer_string_append(name.get(), "_GLOBAL__sub_I_");
    const char *base = main_path;
    for (const char *p = base; *p; p++)
        if (*p == '/')
            base = p + 1;
    /* [impl.clang]: each character that cannot continue a pp-number
       ([lex.ppnumber]) replaced by _ */
    for (const char *p = base; *p; p++) {
        char k = *p;
        if (!((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') ||
              (k >= '0' && k <= '9') || k == '_' || k == '.'))
            k = '_';
        common::buffer_append(name.get(), &k, 1);
    }
    Symbol start = back_end.start_function(name.data(), name.size());
    vir::Function built{};
    begin_function(start, false);
    FunctionBuilder b = body_builder(built, signature);
    call_imported_initializers(b);
    call_each(calls, b);
    (void)finish_void_body(context.location(context.translation_unit), built,
                           b);
}

bool Lowering::has_initialized_objects(Scope region, ModuleUnitNumber unit)
{
    const ModuleUnits &units = context.module_units();
    for (Declaration d : region) {
        if (auto inner = d.as_namespace()) {
            if (has_initialized_objects(inner->members(), unit))
                return true;
            continue;
        }
        if (units.unit_of(d.index()) != unit &&
            !units.is_shared(d.index(), unit))
            continue;
        if (auto v = d.as_variable()) {
            if (v->is_defined() && !v->is_pattern() && !v->binding() &&
                initialized_with_effects(*v))
                return true;
        } else if (auto c = d.as_class(); c && !d.is_pattern()) {
            for (Declaration member : c->members())
                if (auto object = member.as_variable();
                    object && object->is_defined() &&
                    initialized_with_effects(*object))
                    return true;
        }
    }
    return false;
}

bool Lowering::has_initializer(ModuleUnitNumber unit)
{
    if (has_initialized_objects(context.global_scope(), unit))
        return true;
    uint32_t next = 0;
    while (auto imported = context.module_units().direct_import(unit, next))
        if (has_initializer(*imported))
            return true;
    return false;
}

bool Lowering::imports_initialized_units()
{
    uint32_t next = 0;
    while (auto imported =
               context.module_units().direct_import(own_module_unit, next))
        if (has_initializer(*imported))
            return true;
    return false;
}

/* [basic.start.dynamic]/2, [impl.clang]: what the imported interface units and
   partitions initialize comes before the unit's own */
void Lowering::call_imported_initializers(FunctionBuilder &b)
{
    OwnedArray<Symbol> calls;
    uint32_t next = 0;
    while (auto imported =
               context.module_units().direct_import(own_module_unit, next)) {
        if (!has_initializer(*imported))
            continue;
        OwnedBuffer whole;
        std::string_view name = context.module_imports().unit_name(*imported);
        common::buffer_append(whole.get(), name.data(), name.size());
        common::buffer_append(whole.get(), "", 1);
        OwnedBuffer symbol;
        Mangler(context, symbol.get())
            .module_initializer_symbol(context.name_of(whole.data()));
        calls.append(back_end.declared_function(symbol.data(), symbol.size()));
    }
    call_each(calls, b);
}

/* [module.unit], [impl.clang]: the initializer of a module interface unit or
   partition, a function that the units importing it call before their own
   initialization and that the program's start runs too: with something to
   initialize, it does so the first time alone */
void Lowering::module_initializer(const OwnedArray<Symbol> &calls)
{
    OwnedBuffer name;
    Mangler(context, name.get())
        .module_initializer_symbol(*context.module_name());
    Symbol start = back_end.start_function(name.data(), name.size(), false);
    vir::Function built{};
    codegen::gen::Signature signature;
    begin_function(start, false);
    FunctionBuilder b = body_builder(built, signature);
    if (!calls.empty() || imports_initialized_units()) {
        common::buffer_string_append(name.get(), "__in_chrg");
        Symbol guard = back_end.object(name.data(), name.size(), 1, 1, false,
                                       ObjectLinkage::Internal);
        const codegen::gen::Place first = {
            .address = static_address(guard, ObjectLinkage::Internal, b),
            .scalar = Scalar::U8,
            .align = 1};
        BlockLabel run = b.label();
        BlockLabel ran = b.label();
        b.branch_if(b.load(first), ran, run);
        b.place(run);
        b.store(first, b.integer(vir::Type::I32, 1));
        call_imported_initializers(b);
        call_each(calls, b);
        b.branch(ran);
        b.place(ran);
    }
    (void)finish_void_body(context.location(context.translation_unit), built,
                           b);
}

/* [impl.clang]: one function per init_priority, _GLOBAL__I_ and the
   priority in six digits, run from .init_array.<priority>; a priority's
   variables in the order of their definitions */
void Lowering::initialize_by_priority(
    const OwnedArray<PrioritizedCall> &prioritized)
{
    uint16_t done_to = 0;
    for (;;) {
        uint16_t next = UINT16_MAX;
        bool any = false;
        for (const PrioritizedCall &p : prioritized)
            if (p.priority > done_to && p.priority <= next) {
                next = p.priority;
                any = true;
            }
        if (!any)
            return;
        done_to = next;
        std::array<char, 24> name{};
        int length = snprintf(name.data(), name.size(), "_GLOBAL__I_%06u",
                              static_cast<unsigned>(next));
        Symbol start = back_end.defined_function(
            name.data(), static_cast<size_t>(length), true);
        OwnedArray<Symbol> calls;
        for (const PrioritizedCall &p : prioritized)
            if (p.priority == next)
                calls.append(p.call);
        codegen::gen::Signature signature;
        vir::Function built{};
        begin_function(start, false);
        FunctionBuilder b = body_builder(built, signature);
        call_each(calls, b);
        if (!finish_void_body(dynamic_initializers[0].of.where(), built, b))
            return;
        back_end.run_at(start, true, false, next);
    }
}

/* -fno-threadsafe-statics: to `mine` the first time, else to `made`.  [impl.clang]:
   the guard is set before the initialization, which so runs once whatever
   comes of it */
void Lowering::guard_first(Value guard, BlockLabel mine, BlockLabel made,
                           FunctionBuilder &b)
{
    const codegen::gen::Place first = {
        .address = guard, .scalar = Scalar::U8, .align = 1};
    BlockLabel unmade = b.label();
    b.branch_if(b.load(first), made, unmade);
    b.place(unmade);
    b.store(first, b.integer(vir::Type::I32, 1));
    b.branch(mine);
}

/* [abi:guards]: to `mine` with the guard acquired, else to `made` */
void Lowering::guard_acquire(Value guard, BlockLabel mine, BlockLabel made,
                             FunctionBuilder &b)
{
    /* (the four bytes the first is in: the targets are little-endian) */
    Value seen =
        b.atomic_load({.address = guard, .scalar = Scalar::I32, .align = 4});
    Value first = b.binary(Binary::And, seen, b.integer(vir::Type::I32, 0xff),
                           false, false);
    BlockLabel unmade = b.label();
    b.branch_if(first, made, unmade);
    b.place(unmade);
    Value acquired =
        runtime_call("__cxa_guard_acquire", {&guard, 1}, Scalar::I32, false, b);
    b.branch_if(acquired, mine, made);
}

/* [stmt.dcl]/3: a block variable of static storage duration "is
   initialized the first time control passes through its declaration"; a
   constant initialization ([basic.start.static]/2) is done before, so it
   needs no guard.  [abi:guards]: the guard's first byte read with acquire
   semantics, then __cxa_guard_acquire, the initialization, the
   destructor's registration and __cxa_guard_release */
void Lowering::static_local(Variable v, FunctionBuilder &b)
{
    if (registry) {
        hack_refused = failed = true;
        return;
    }
    if (!context.layout(v.type())) {
        refuse(v.where(), "stmt.dcl", "lowering a static local of this type");
        return;
    }
    uint32_t earlier = context.local_static_number(v);
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    if (lowered)
        mangler.local_symbol(*lowered, v, earlier);
    /* ([abi:vague]: an inline function's or a specialization's is one
       object in the program, unless its name is this unit's alone) */
    bool shared = lowered && !unit_local(*lowered, mangler) &&
                  (made_where_used(*lowered) || (hack_lowerers > 1 && hack_split(lowered->index().hashed())) ||
                   lowered->explicitly() == Explicitly::Instantiated);
    ObjectLinkage linkage = ObjectLinkage::Internal;
    if (shared)
        linkage = ObjectLinkage::Vague;
    if (v.is_thread_local())
        linkage = per_thread(linkage);
    /* (a constructor's body is lowered twice, C1 and C2: one object) */
    Optional<StaticLocal> earlier_body;
    for (const StaticLocal &made : guarded_locals)
        if (made.of == v)
            earlier_body = made;
    if (!earlier_body) {
        if (symbols[v.index()])
            return;
        Restore<ObjectLinkage> linked(naming_linkage);
        if (shared)
            naming_linkage = ObjectLinkage::Vague;
        StaticInitialization made = static_object(v, name, linkage);
        if (made == StaticInitialization::Refused) {
            failed = true;
            return;
        }
        symbol_attributes(v, *symbols[v.index()]);
        bool dynamic = made == StaticInitialization::Dynamic;
        /* (one named before its definition is referenced by a declaration,
           another symbol of the same name) */
        bool named = false;
        for (Variable other : named_locals)
            named = named || other == v;
        if (!shared || named || (hack_lowerers > 1 && hack_split(lowered->index().hashed())))
            back_end.keep(*symbols[v.index()]);
        /* ([impl.clang]: without optimization one nothing reads is there
           when its function is) */
        else if (back_end.is_unoptimized())
            back_end.keep_with(*symbols[v.index()], *building);
        /* (no control reaches it: its object alone) */
        if (b.is_terminated())
            return;
        if (!dynamic && !destroyed_at_exit(v))
            return;
        warn_static_storage(v, dynamic);
        StaticLocal local{.of = v, .guard = {}, .initialize = dynamic};
        if (!v.is_thread_local() || !context.microsoft_layout())
            local.guard = guard_variable(v, name, linkage);
        else if (!thread_guard(v, shared, linkage, local))
            return;
        guarded_locals.append(local);
        earlier_body = local;
    }
    StaticLocal local = *earlier_body;
    if (v.is_thread_local()) {
        thread_static_local(local, name, linkage, b);
        return;
    }
    Value guard = b.symbol_address(local.guard.reference());
    BlockLabel mine = b.label();
    BlockLabel done_ = b.label();
    bool microsoft = context.microsoft_layout();
    /* (Microsoft's guards are always safe) */
    const bool locks = microsoft || context.statics_thread_safe();
    if (microsoft)
        microsoft_guard_acquire(guard, mine, done_, b);
    else if (!locks)
        guard_first(guard, mine, done_, b);
    else
        guard_acquire(guard, mine, done_, b);
    b.place(mine);
    uint32_t mark = live.size();
    /* [stmt.dcl]/3: "If the initialization exits by throwing an exception,
       the initialization is not complete" */
    if (locks && back_end.exceptions())
        live.append({.of = none_value,
                     .at = guard,
                     .kind = LiveObject::Kind::Guard,
                     .unwinding_only = true});
    {
        Restore<Optional<const OwnedBuffer &>> named(naming);
        Restore<uint32_t> counted(naming_count, 0);
        Restore<ObjectLinkage> linked(naming_linkage, ObjectLinkage::Internal);
        if (shared)
            naming_linkage = ObjectLinkage::Vague;
        naming = name;
        initialize_static(v, *symbols[v.index()], local.initialize, b);
    }
    live.resize(mark);
    const char *release = "__cxa_guard_release";
    if (microsoft)
        release = "_Init_thread_footer";
    if (locks)
        runtime_call(release, {&guard, 1}, none_value, false, b);
    b.branch(done_);
    b.place(done_);
}

/* [impl.clang]: a member of a local class names the static local of a
   function nothing calls, whose return type alone is used */
void Lowering::define_enclosing(Variable local)
{
    if (symbols[local.index()])
        return;
    for (Optional<Scope> s = local.scope(); s; s = s->enclosing())
        if (auto f = s->function()) {
            /* (a specialization is emitted with it, one of this unit alone
               is not) */
            Symbol made = function_symbol(*f);
            if (!has_local_symbol(*f))
                back_end.keep(made);
            return;
        }
}

/* HACK: the function that has it is another process's, and so is it */
static bool local_of_foreign(Variable local)
{
    for (Optional<Scope> s = local.scope(); s; s = s->enclosing())
        if (auto f = s->function(); f && hack_foreign(f->index().hashed()))
            return true;
    return false;
}

void Lowering::every_named_local_defined()
{
    for (Variable v : named_locals)
        if (!symbols[v.index()] && !local_of_foreign(v)) {
            context.not_yet(v.where(), "temp.arg.nontype",
                            "the address of a static variable of a function "
                            "this unit does not define");
            failed = true;
            return;
        }
}

/* a variable of static storage duration's symbol: made by variable() or
   static_local(), or at its first use: an extern declaration's, a
   constexpr variable's, or one defined later; none for another variable */
Optional<Symbol> Lowering::variable_symbol(Variable v)
{
    if (registry) {
        if (auto made = symbols[v.index()])
            return made;
        HackLock hack;
        auto made = registry->variable_symbol(v);
        symbols[v.index()] = made;
        return made;
    }
    if (auto made = symbols[v.index()])
        return made;
    if (v.storage_duration() != StorageDuration::Static)
        return none_value;
    /* [temp.arg.nontype]: a block's, named outside its function's body: its
       definition is that body's (every_named_local_defined()) */
    if (v.scope().is_block() && v.is_defined()) {
        auto layout = context.layout(v.type());
        if (!layout) {
            context.not_yet(v.where(), "basic.types",
                            "the address of an object of incomplete type");
            return none_value;
        }
        OwnedBuffer name;
        SymbolName(context, name.get()).symbol(v);
        named_locals.append(v);
        return back_end.declared_bytes(name.data(), name.size(), layout->size,
                                       layout->alignment, false);
    }
    if (!v.is_defined() || context.is_imported(v) || defined_elsewhere(v) ||
        v.explicitly() == Explicitly::InstantiatedElsewhere) {
        /* (an array of unknown bound: its size is its definition's) */
        Type object = v.type();
        if (auto array = object.as_array(); array && !array->has_bound())
            object = array->element();
        /* [basic.types]/5: of a class this unit never completes, its address
           alone is used: a byte, aligned to one */
        uint64_t size = 1;
        uint32_t alignment = 1;
        if (object.is_complete() || !object.as_class()) {
            auto layout = context.layout(object);
            if (!layout) {
                context.not_yet(v.where(), "basic.types",
                                "the address of an object of incomplete type");
                return none_value;
            }
            size = layout->size;
            alignment = layout->alignment;
        }
        OwnedBuffer name;
        SymbolName(context, name.get()).symbol(v);
        symbols[v.index()] = back_end.declared_bytes(
            name.data(), name.size(), size, alignment, v.is_thread_local());
        symbol_attributes(v, *symbols[v.index()]);
        /* [dcl.constinit]/1: another unit's declared constinit "has static
           initialization" */
        if (v.thread_storage() == ThreadStorage::Dynamic &&
            (!v.is_constinit() || !trivially_destructible(object)))
            (void)declare_thread_variable(v, ObjectLinkage::ExternalThread,
                                          true);
        return symbols[v.index()];
    }
    namespace_object(v);
    return symbols[v.index()];
}

} // namespace cplusplus::sema

} // extern "C++"
