/*
 * exceptions.cpp: [except] in VIR (doc/PLAN-vir-eh.md): what an exception
 * leaving a scope undoes, the landing pads of the calls that may throw, the
 * throw-expression and the try block, by the Itanium C++ ABI's run-time
 * library ([abi:eh-level-ii-c-abi]).  Microsoft's differs in what is thrown
 * and in how a handler begins and ends (microsoft-exceptions.cpp).
 *
 * The cleanups of what is lowered are the list `live`.  The first call that
 * unwinds through an entry gives it a node; the nodes' code is written at
 * the function's end, each the entry's cleanup and a jump to the one around
 * it, so a cleanup is written once however many calls unwind to it.
 */
module;

#include <optional>
#include <array>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;
import :model;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;
using Kind = StatementKind;

static Place selector_at(Value address)
{
    return {.address = address, .scalar = Scalar::I32, .align = 4};
}

void Lowering::begin_unwinding(bool terminates)
{
    live.resize(0);
    unwind_nodes.resize(0);
    try_handlers.resize(0);
    try_regions.resize(0);
    pending_gotos.resize(0);
    returned_in = none_value;
    function_serial++;
    deallocations.resize(0);
    deallocation_arguments.resize(0);
    exception_slot = none_value;
    selector_slot = none_value;
    resume_block = none_value;
    terminate_block = none_value;
    terminate_pad = none_value;
    filter_pad = none_value;
    function_terminates = terminates;
    function_filters = false;
    allowed_exceptions.resize(0);
    parameters_live = 0;
    cleaning_up = false;
    unwinding_depth = none_value;
    subobjects_from = 0;
    subobjects_destroyed = false;
    caught_object = none_value;
}

/* whether an exception `f` does not allow calls std::unexpected
   ([impl.clang]: with Microsoft's ABI and on WebAssembly throw ( ) is
   noexcept, and one with types allows every exception) */
bool Lowering::filters_exceptions(Function f) const
{
    return back_end.exceptions() && !context.microsoft_layout() &&
           !vir::target_is_wasm(back_end.target()) &&
           f.definition_parameters().dynamic_exceptions();
}

void Lowering::allow_exceptions(Function f)
{
    if (!filters_exceptions(f))
        return;
    function_filters = true;
    ParameterList written = f.definition_parameters();
    for (uint32_t i = 0; i < written.allowed_exception_count(); i++) {
        Type type = written.allowed_exception(i);
        if (auto reference = type.as_reference())
            type = reference->referred();
        type = context.adjusted_parameter(type).unqualified();
        allowed_exceptions.append(caught_as(type).reference());
    }
}

/* ([impl.clang]: of every function with a declaration, implicit ones too) */
void Lowering::instrument(Symbol self, FunctionBuilder &b)
{
    if (!back_end.instruments_functions() ||
        (lowered && asked_of(*lowered).asks(SymbolRequest::NoInstrument)))
        return;
    b.instrument(runtime_function("__cyg_profile_func_enter").reference(),
                 runtime_function("__cyg_profile_func_exit").reference(),
                 self.reference());
}

Symbol Lowering::runtime_function(const char *name)
{
    if (registry) {
        HackLock hack;
        return registry->runtime_function(name);
    }
    for (const RuntimeSymbol &made : runtime_symbols)
        if (!strcmp(made.name, name))
            return made.symbol;
    Symbol made = back_end.declared_function(name, strlen(name));
    runtime_symbols.append({.name = name, .symbol = made});
    return made;
}

Value Lowering::runtime_call(const char *name, CheckedSpan<const Value> given,
                             Optional<Scalar> result, bool may_throw,
                             FunctionBuilder &b)
{
    codegen::gen::Signature signature;
    if (result)
        signature.result(*result);
    OwnedArray<Value> pieces;
    for (Value value : given) {
        /* (a size_t or a ptrdiff_t) */
        value = to_word(value, b);
        Scalar scalar = Scalar::I64;
        if (value.type == vir::Type::Ptr)
            scalar = Scalar::Ptr;
        else if (value.type == vir::Type::I32)
            scalar = Scalar::I32;
        signature.parameter(scalar);
        pieces.append(b.to_piece(value, scalar));
    }
    Value callee = b.symbol_address(runtime_function(name).reference());
    before_call(may_throw, b);
    Value made =
        b.call(callee, signature, pieces.data(), pieces.size(),
               result.value_or(Scalar::I32), static_cast<bool>(result));
    b.unwind_to({});
    return made;
}

/* whether a try block's handlers are in or around the unwind node `node` */
bool Lowering::handler_around(uint32_t node) const
{
    for (uint32_t n = node; n; n = unwind_nodes[n - 1].outer)
        if (unwind_nodes[n - 1].entry.kind == LiveObject::Kind::Try)
            return true;
    return false;
}

/* a node for each of the first `depth` entries, made around it; the
   innermost's number (0: nothing to undo) */
uint32_t Lowering::unwind_node(uint32_t depth, FunctionBuilder &b)
{
    uint32_t i = depth;
    while (i > 0 && !live[i - 1].node)
        i--;
    uint32_t outer = 0;
    if (i > 0)
        outer = live[i - 1].node;
    for (; i < depth; i++) {
        LiveObject &entry = live[i];
        if ((function_terminates && i < parameters_live) ||
            entry.kind == LiveObject::Kind::Done)
            continue;
        /* (the stack a variable length array took: this function runs on
           after it in a handler alone) */
        bool needless = entry.kind == LiveObject::Kind::Object;
        /* (nor in Microsoft's, whose end sets the stack back) */
        if (needless && entry.of)
            needless = trivially_destructible(*entry.of);
        else if (needless)
            needless = context.microsoft_layout() || !handler_around(outer);
        if (needless)
            continue;
        unwind_nodes.append({.entry = entry,
                             .outer = outer,
                             .block = b.label(),
                             .pad = none_value});
        outer = unwind_nodes.size();
        entry.node = outer;
    }
    return outer;
}

Optional<BlockLabel> Lowering::unwind_pad(FunctionBuilder &b)
{
    if (!back_end.exceptions())
        return none_value;
    uint32_t node = 0;
    if (!cleaning_up)
        node = unwind_node(unwinding_depth.value_or(live.size()), b);
    if (!node && !cleaning_up && !function_terminates && !function_filters)
        return none_value;
    if (!exception_symbols)
        exception_symbols = back_end.exception_symbols();
    b.personality(exception_symbols->personality.reference());
    if (!exception_slot) {
        /* (a coroutine is not suspended while it unwinds) */
        Restore<bool> on_stack(b.on_stack, true);
        exception_slot = b.slot(8, 8);
        selector_slot = b.slot(4, 4);
    }
    if (!node && !cleaning_up && function_filters) {
        if (!filter_pad)
            filter_pad = b.label();
        return filter_pad;
    }
    if (!node) {
        if (!terminate_pad)
            terminate_pad = b.label();
        return terminate_pad;
    }
    UnwindNode &inner = unwind_nodes[node - 1];
    if (!inner.pad)
        inner.pad = b.label();
    return inner.pad;
}

void Lowering::before_call(bool may_throw, FunctionBuilder &b)
{
    b.unwind_to({});
    if (!may_throw)
        return;
    if (auto pad = unwind_pad(b))
        b.unwind_to(*pad);
}

/* [abi:rtti-layout], the LSDA's clauses: the types the handlers around the
   call catch, innermost first, up to one that catches everything */
void Lowering::landing_pad(uint32_t node, FunctionBuilder &b)
{
    OwnedArray<uint32_t> types;
    bool cleanup = false;
    bool caught = false;
    for (uint32_t n = node; n && !caught; n = unwind_nodes[n - 1].outer) {
        const LiveObject &entry = unwind_nodes[n - 1].entry;
        if (entry.kind != LiveObject::Kind::Try) {
            cleanup = true;
            continue;
        }
        TryRegion region = try_regions[entry.action];
        for (uint32_t i = 0; i < region.count && !caught; i++) {
            const TryHandler &one = try_handlers[region.first + i];
            caught = !one.type;
            if (one.type)
                types.append(one.type->reference());
        }
    }
    if (caught || function_terminates)
        types.append(0);
    receive_exception(*unwind_nodes[node - 1].pad, types, cleanup, caught, b);
    b.branch(unwind_nodes[node - 1].block);
}

/* the landing pad placed, whose clauses are `types` and, unless one of them
   catches everything, the exceptions the function allows */
void Lowering::receive_exception(BlockLabel pad,
                                 const OwnedArray<uint32_t> &types,
                                 bool cleanup, bool caught, FunctionBuilder &b)
{
    std::optional<codegen::gen::ExceptionFilter> filter;
    if (function_filters && !caught)
        filter = {.types = allowed_exceptions.data(),
                  .count = allowed_exceptions.size()};
    cleanup = cleanup || (types.empty() && !filter);
    Value selector{};
    Value exception = b.landing_pad(pad, types.data(), types.size(), cleanup,
                                    selector, filter);
    b.store(pointer_place(*exception_slot), exception);
    b.store(selector_at(*selector_slot), selector);
}

void Lowering::go_on_unwinding(uint32_t outer, FunctionBuilder &b)
{
    if (outer) {
        b.branch(unwind_nodes[outer - 1].block);
        return;
    }
    Optional<BlockLabel> *last = &resume_block;
    if (function_terminates)
        last = &terminate_block;
    if (!*last)
        *last = b.label();
    b.branch(**last);
}

void Lowering::unwind_block(uint32_t node, FunctionBuilder &b)
{
    const UnwindNode &n = unwind_nodes[node - 1];
    LiveObject entry = n.entry;
    uint32_t outer = n.outer;
    b.place(n.block);
    if (entry.kind == LiveObject::Kind::Try) {
        TryRegion region = try_regions[entry.action];
        Value selector = b.load(selector_at(*selector_slot));
        /* (Microsoft's cleanups run apart, with no handler chosen) */
        BlockLabel unhandled = b.label();
        bool cleanup_alone = context.microsoft_layout();
        /* [except.handle]/4: "The handlers for a try block are tried in
           order of appearance." */
        for (uint32_t i = 0; i < region.count; i++) {
            TryHandler one = try_handlers[region.first + i];
            if (!one.type && cleanup_alone) {
                b.branch_if(selector, one.at, unhandled);
                b.place(unhandled);
                break;
            }
            if (!one.type) {
                b.branch(one.at);
                return;
            }
            BlockLabel next = b.label();
            b.branch_if(b.selects(selector, one.type->reference()), one.at,
                        next);
            b.place(next);
        }
        go_on_unwinding(outer, b);
        return;
    }
    clean_up(entry, b);
    go_on_unwinding(outer, b);
}

void Lowering::finish_unwinding(Location at, FunctionBuilder &b)
{
    b.unwind_to({});
    cleaning_up = true;
    for (uint32_t node = 1; node <= unwind_nodes.size() && !failed; node++) {
        if (unwind_nodes[node - 1].pad)
            landing_pad(node, b);
        unwind_block(node, b);
    }
    if (failed)
        return;
    BlockLabel terminates = b.label();
    if (terminate_block && context.microsoft_layout()) {
        /* (as in unwind_block) */
        if (!resume_block)
            resume_block = b.label();
        b.place(*terminate_block);
        b.branch_if(b.load(selector_at(*selector_slot)), terminates,
                    *resume_block);
        terminate_block = terminates;
    }
    if (filter_pad) {
        receive_exception(*filter_pad, {}, false, false, b);
        if (!resume_block)
            resume_block = b.label();
        b.branch(*resume_block);
    }
    if (resume_block) {
        b.place(*resume_block);
        /* ([abi:exceptions] the selector of an exception a filter does not
           allow is negative) */
        if (function_filters) {
            BlockLabel unexpected = b.label();
            BlockLabel allowed = b.label();
            Value none = b.integer(vir::Type::I32, 0);
            b.branch_if(b.compare(codegen::gen::Compare::Lt,
                                  b.load(selector_at(*selector_slot)), none,
                                  true),
                        unexpected, allowed);
            b.place(unexpected);
            Value exception = b.load(pointer_place(*exception_slot));
            runtime_call("__cxa_call_unexpected", {&exception, 1}, none_value,
                         false, b);
            b.trap();
            b.place(allowed);
        }
        b.resume(b.load(pointer_place(*exception_slot)),
                 b.load(selector_at(*selector_slot)));
    }
    /* [except.terminate]/1: std::terminate, the exception being handled
       ([abi:eh-2.5.3]) */
    if (terminate_pad) {
        Value exception = b.landing_pad(*terminate_pad, true);
        b.store(pointer_place(*exception_slot), exception);
        if (!terminate_block)
            terminate_block = b.label();
        b.branch(*terminate_block);
    }
    if (terminate_block) {
        b.place(*terminate_block);
        codegen::gen::Signature signature;
        signature.parameter(Scalar::Ptr);
        Value exception =
            b.to_piece(b.load(pointer_place(*exception_slot)), Scalar::Ptr);
        if (context.microsoft_layout()) {
            runtime_call("__vccxx_terminate", {&exception, 1}, none_value,
                         false, b);
            b.trap();
            cleaning_up = false;
            return;
        }
        if (registry && !terminating) {
            HackLock hack;
            if (!registry->terminating) {
                registry->terminating = back_end.inline_function("__clang_call_terminate", 22);
                registry->terminating_at = at;
                back_end.visibility(*registry->terminating, "hidden");
            }
            terminating = registry->terminating;
        }
        if (!terminating) {
            static constexpr const char *name = "__clang_call_terminate";
            terminating = back_end.inline_function(name, strlen(name));
            terminating_at = at;
            back_end.visibility(*terminating, "hidden");
        }
        (void)b.call(b.symbol_address(terminating->reference()), signature,
                     &exception, 1, Scalar::I32, false);
        b.trap();
    }
    cleaning_up = false;
}

/* [impl.clang]: __clang_call_terminate(exception), one in the program:
   the exception is handled ([abi:eh-2.5.3]), and std::terminate called */
void Lowering::terminating_body()
{
    terminating_defined = true;
    if (!exception_symbols)
        exception_symbols = back_end.exception_symbols();
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    vir::Function built{};
    begin_function(*terminating, false);
    FunctionBuilder b = body_builder(built, signature);
    codegen::gen::Signature begin;
    begin.result(Scalar::Ptr);
    begin.parameter(Scalar::Ptr);
    Value exception = b.parameter(0, Scalar::Ptr);
    (void)b.call(b.symbol_address(exception_symbols->begin_catch.reference()),
                 begin, &exception, 1, Scalar::Ptr, true);
    codegen::gen::Signature terminate;
    (void)b.call(b.symbol_address(exception_symbols->terminate.reference()),
                 terminate, Scalar::I32, false);
    b.trap();
    (void)finish_void_body(*terminating_at, built, b);
}

void Lowering::clean_up(const LiveObject &entry, FunctionBuilder &b)
{
    if (entry.kind == LiveObject::Kind::Done ||
        entry.kind == LiveObject::Kind::Try)
        return;
    Optional<BlockLabel> skip;
    if (entry.flag) {
        skip = b.label();
        BlockLabel made = b.label();
        b.branch_if(
            b.load(
                {.address = *entry.flag, .scalar = Scalar::Bool, .align = 1}),
            made, *skip);
        b.place(made);
    }
    switch (entry.kind) {
    case LiveObject::Kind::Object:
        /* [ext:clang_vla]: the stack as it was before the array */
        if (entry.of && entry.base)
            destroy(*entry.of->as_class(), entry.at, b, entry.base);
        else if (entry.of)
            destroy(*entry.of, entry.at, b);
        else
            b.stack_restore(entry.at);
        break;
    case LiveObject::Kind::Elements:
        destroy_elements(*entry.of->as_class(), entry.at, *entry.extent, b);
        break;
    case LiveObject::Kind::Storage:
        deallocate(deallocations[entry.action], b);
        break;
    case LiveObject::Kind::Exception:
        runtime_call("__cxa_free_exception", {&entry.at, 1}, none_value, false,
                     b);
        break;
    case LiveObject::Kind::Handled:
        if (context.microsoft_layout()) {
            end_microsoft_handler(entry, b);
            break;
        }
        runtime_call("__cxa_end_catch", {}, none_value, entry.throws, b);
        break;
    case LiveObject::Kind::Guard: {
        const char *aborts = "__cxa_guard_abort";
        if (context.microsoft_layout())
            aborts = "_Init_thread_abort";
        runtime_call(aborts, {&entry.at, 1}, none_value, false, b);
        break;
    }
    case LiveObject::Kind::Cleanup:
        run_cleanup(entry, b);
        break;
    case LiveObject::Kind::Coroutine:
        call_coroutine(suspending.destroy, entry.at, b);
        break;
    case LiveObject::Kind::Body:
        finally_suspended(b);
        break;
    case LiveObject::Kind::Try:
    case LiveObject::Kind::Done:
        break;
    }
    if (skip)
        b.place(*skip);
}

void Lowering::retire(uint32_t index)
{
    live[index].kind = LiveObject::Kind::Done;
    /* (the nodes of those inside it unwind through it) */
    for (uint32_t i = index; i < live.size(); i++)
        live[i].node = 0;
}

void Lowering::constructed(Type type, Value at, Optional<BaseSubobject> base)
{
    if (!guards_parts() || trivially_destructible(type))
        return;
    LiveObject made{.of = type, .at = at, .unwinding_only = true};
    made.base = base;
    live.append(made);
}

/* the number of entries guard_subobjects() makes */
uint32_t Lowering::guarded_subobjects(Class c)
{
    uint32_t count = 0;
    if (c.key() == ClassKey::Union)
        return count;
    for (BaseClass base : c.bases())
        count += static_cast<uint32_t>(!base.virtual_ &&
                                       base.base.has_nontrivial_destructor());
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member && !member->is_anonymous_union())
            count +=
                static_cast<uint32_t>(!trivially_destructible(member->type()));
    return count;
}

void Lowering::guard_subobjects(Class c, Value at, FunctionBuilder &b)
{
    subobjects_from = live.size();
    if (!back_end.exceptions() || c.key() == ClassKey::Union)
        return;
    for (BaseClass base : c.bases()) {
        if (base.virtual_ || !base.base.has_nontrivial_destructor())
            continue;
        Value place = at;
        if (base.offset)
            place = b.offset(at, static_cast<int64_t>(base.offset));
        constructed(Type::of_class(base.base), place,
                    base_subobject(c, base.base, base.offset, b));
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || member->is_anonymous_union() ||
            trivially_destructible(member->type()))
            continue;
        Value place = at;
        if (member->offset())
            place = b.offset(at, static_cast<int64_t>(member->offset()));
        constructed(member->type(), place);
    }
}

void Lowering::destroy_elements(Class c, Value begin, Value extent,
                                FunctionBuilder &b)
{
    auto size = static_cast<int64_t>(context.layout(Type::of_class(c))->size);
    BlockLabel test = b.label();
    BlockLabel body = b.label();
    BlockLabel done_ = b.label();
    b.place(test);
    Value current = b.load(pointer_place(extent));
    b.branch_if(b.compare(codegen::gen::Compare::Ne, current, begin, false),
                body, done_);
    b.place(body);
    Value element = b.offset(current, -size);
    b.store(pointer_place(extent), element);
    /* [except.ctor]/3: the elements left are destroyed when one throws */
    uint32_t mark = live.size();
    Restore<Optional<uint32_t>> depth(unwinding_depth);
    if (!cleaning_up && back_end.exceptions() && destruction_throws(c)) {
        /* (inside the entries around what is destroyed, not all of `live`) */
        uint32_t outer = unwind_node(unwinding_depth.value_or(mark), b);
        LiveObject rest{.of = Type::of_class(c),
                        .at = begin,
                        .kind = LiveObject::Kind::Elements,
                        .unwinding_only = true};
        rest.extent = extent;
        unwind_nodes.append({.entry = rest,
                             .outer = outer,
                             .block = b.label(),
                             .pad = none_value});
        rest.node = unwind_nodes.size();
        live.append(rest);
        unwinding_depth = live.size();
    }
    destroy(c, element, b);
    live.resize(mark);
    b.branch(test);
    b.place(done_);
}

/* [expr.throw]/3: "A throw-expression with no operand rethrows the
   currently handled exception" ([abi:eh-2.5.4]) */
void Lowering::rethrow(FunctionBuilder &b)
{
    if (context.microsoft_layout()) {
        throw_microsoft(none_value, Type::fundamental(FundamentalType::Void),
                        {}, b);
        return;
    }
    runtime_call("__cxa_rethrow", {}, none_value, true, b);
    b.trap();
}

/* [except.throw]/3: "Throwing an exception copy-initializes a temporary
   object, called the exception object", in memory of the run-time
   library's (/4), which __cxa_throw takes over */
void Lowering::throw_expression(Expression e, FunctionBuilder &b)
{
    /* (with -fno-exceptions a system header's is thrown all the same) */
    if (!back_end.exceptions() && !back_end.exceptions_are_ignored()) {
        refuse(e.where(), "except.throw",
               "a throw-expression without exceptions enabled");
        return;
    }
    auto operand = e.thrown();
    if (!operand) {
        rethrow(b);
        return;
    }
    Type type = operand->type().unqualified();
    auto layout = context.layout(type);
    auto scalar = scalar_of(type);
    auto c = type.as_class();
    bool object_value = c || is_wide(type) || type.as_complex() ||
                        points_to_member_function(type);
    if (!layout || (!scalar && !object_value)) {
        refuse(e.where(), "except.throw", "an exception of this type");
        return;
    }
    if (context.microsoft_layout()) {
        throw_microsoft(operand, type, *layout, b);
        return;
    }
    Symbol information = type_info(type);
    Value size = b.integer(vir::Type::I64, static_cast<int64_t>(layout->size));
    Value object = runtime_call("__cxa_allocate_exception", {&size, 1},
                                Scalar::Ptr, false, b);
    uint32_t mark = live.size();
    LiveObject storage{.of = none_value,
                       .at = object,
                       .kind = LiveObject::Kind::Exception,
                       .unwinding_only = true};
    live.append(storage);
    initialize_exception(*operand, type, object, b);
    retire(mark);
    Value destructor = b.integer(vir::Type::Ptr, 0);
    if (c && c->has_nontrivial_destructor())
        destructor = b.symbol_address(destructor_symbol(*c, true).reference());
    std::array<Value, 3> given = {
        object, b.symbol_address(information.reference()), destructor};
    runtime_call("__cxa_throw", {given.data(), given.size()}, none_value, true,
                 b);
    b.trap();
}

void Lowering::initialize_exception(Expression operand, Type type, Value object,
                                    FunctionBuilder &b)
{
    if (type.as_class() || is_wide(type) || type.as_complex() ||
        points_to_member_function(type)) {
        initialize_object(operand, object, false, b);
        return;
    }
    Scalar scalar = *scalar_of(type);
    b.store({.address = object,
             .scalar = scalar,
             .align = codegen::gen::scalar_size(scalar)},
            expression(operand, b));
}

/* [except.pre]: the body, whose exceptions unwind to the handlers; each
   handler's code, when something in the body may throw.  [impl.clang]
   With -fignore-exceptions nothing does, and clang emits the body alone; so
   it does with -fno-exceptions, whose try blocks are of system headers */
void Lowering::try_statement(Statement s, FunctionBuilder &b,
                             Optional<Function> whole, bool complete)
{
    bool disabled = back_end.exceptions_are_ignored();
    if (!disabled && !back_end.exceptions()) {
        refuse(s.where(), "except.pre", "a try block without exceptions");
        return;
    }
    TryRegion region = try_region(b);
    for (Statement one : s.handlers()) {
        if (disabled)
            break;
        TryHandler made{.type = none_value, .at = b.label()};
        if (auto type = one.caught_type())
            made.type = caught_as(*type);
        try_handlers.append(made);
        region.count++;
    }
    uint32_t mark = live.size();
    LiveObject marker{
        .of = none_value, .at = {}, .kind = LiveObject::Kind::Try};
    marker.action = try_regions.size();
    try_regions.append(region);
    live.append(marker);
    if (region.stack)
        b.store(pointer_place(*region.stack), b.stack_save());
    bool constructor = whole && whole->is_constructor();
    bool destructor = whole && whole->name().is_destructor();
    if (constructor)
        initialize_subobjects(*whole->object_class(), *this_value, whole,
                              complete, b);
    if (destructor)
        guard_subobjects(*whole->object_class(), *this_value, b);
    statement(s.body(), b);
    if (failed)
        return;
    BlockLabel done_ = b.label();
    if (!b.is_terminated()) {
        if (destructor)
            leave(b);
        /* (the temporaries the default member initializers keep) */
        if (constructor)
            destroy_live(mark, live.size(), b);
        b.branch(done_);
    }
    bool reached = live[mark].node != 0;
    /* (a goto out of the block destroys what it leaves) */
    end_scope(mark, b);
    /* [except.ctor]/3: "Such destruction is sequenced before entering a
       handler of the function-try-block" */
    subobjects_destroyed = destructor;
    if (reached) {
        uint32_t i = region.first;
        for (Statement one : s.handlers()) {
            b.place(try_handlers[i++].at);
            handler(one, marker.action, constructor || destructor, done_, b);
            if (failed)
                return;
        }
    }
    b.place(done_);
}

/* a try block's handlers, those made from here on */
Lowering::TryRegion Lowering::try_region(FunctionBuilder &b)
{
    TryRegion made{.first = try_handlers.size()};
    if (back_end.exceptions() && context.microsoft_layout()) {
        /* (a coroutine keeps it anew when it goes on) */
        Restore<bool> on_stack(b.on_stack, true);
        made.stack = b.slot(8, 8);
    }
    return made;
}

/* what the landing pads' tables name a handler's type by */
Symbol Lowering::caught_as(Type type)
{
    if (context.microsoft_layout())
        return handler_type(type);
    return type_info(type);
}

/* [except.handle]: __cxa_begin_catch gives the exception object (of a
   pointer type, the pointer itself, converted), the variable is
   initialized from it, and __cxa_end_catch ends the handler however it is
   left ([abi:eh-2.5.3]) */
void Lowering::handler(Statement s, uint32_t region, bool rethrows,
                       BlockLabel done_, FunctionBuilder &b)
{
    uint32_t mark = live.size();
    DebugBlock block(debug);
    debug.place(s.where(), b);
    Value exception = b.load(pointer_place(*exception_slot));
    auto type = s.caught_type();
    auto variable = s.caught_variable();
    LiveObject handled{
        .of = none_value, .at = {}, .kind = LiveObject::Kind::Handled};
    handled.throws = !type || type->as_class() ||
                     (variable && variable->type().as_reference());
    handled.action = region;
    if (context.microsoft_layout()) {
        /* (the library's failure to destroy the exception terminates) */
        handled.throws = false;
        handled.at = exception;
    }
    Restore<Optional<Value>> outer(caught_object);
    bool by_value = variable && !variable->type().as_reference();
    bool copied = by_value && type->as_class();
    if (context.microsoft_layout()) {
        begin_microsoft_handler(handled, variable, copied, b);
    } else if (copied) {
        /* [except.terminate]/1.1: an exception out of the variable's copy
           calls std::terminate */
        caught_object = runtime_call("__cxa_get_exception_ptr", {&exception, 1},
                                     Scalar::Ptr, false, b);
        Restore<bool> terminates(cleaning_up, true);
        live.append(handled);
        local_variable(*variable, b);
        (void)runtime_call("__cxa_begin_catch", {&exception, 1}, Scalar::Ptr,
                           false, b);
    } else {
        Value object = runtime_call("__cxa_begin_catch", {&exception, 1},
                                    Scalar::Ptr, false, b);
        live.append(handled);
        if (type && type->as_pointer()) {
            /* (the reference of a pointer to no class: to the exception
               object itself, after its 32 bytes of header) */
            auto pointee = type->as_pointer()->pointee();
            if (variable && !by_value && !pointee.as_class()) {
                object = b.offset(exception, int64_t{32});
            } else {
                Value slot = b.slot(8, 8);
                b.store(pointer_place(slot), object);
                object = slot;
            }
        }
        caught_object = object;
        if (variable)
            local_variable(*variable, b);
    }
    if (failed)
        return;
    statement(s.body(), b);
    if (failed)
        return;
    if (!b.is_terminated()) {
        /* [except.handle]/14: "The currently handled exception is rethrown
           if control reaches the end of a handler of the function-try-block
           of a constructor or destructor." */
        if (rethrows) {
            rethrow(b);
        } else {
            destroy_live(mark, live.size(), b);
            b.branch(done_);
        }
    }
    /* (a goto out of the handler ends it) */
    end_scope(mark, b);
}

} // namespace cplusplus::sema

} // extern "C++"
