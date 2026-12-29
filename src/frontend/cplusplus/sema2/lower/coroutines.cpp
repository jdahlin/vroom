/*
 * coroutines.cpp: [dcl.fct.def.coroutine], [expr.await]: a coroutine as three functions.
 *
 * `f` allocates the frame, has `f.resume` begin in it (the parameters' copies and the promise),
 * takes the result from the promise and has `f.resume` run the body to its first suspension.
 * `f.resume` is the body /5 describes: its variables are in the frame (codegen/gen.h, frame_in),
 * which it enters at the suspend point the frame is at.  `f.destroy` has it destroy what is live
 * there instead.
 *
 * The frame, as clang's as far as the handle's builtins know it: the resume function, null at the
 * final suspend point, the destroy function, the promise at its own alignment, then
 * CoroutineField's.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using BlockLabel = codegen::gen::Label;
using codegen::gen::Passing;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

Place Lowering::frame_place(CoroutineField field, FunctionBuilder &b)
{
    int64_t at = suspending.fields;
    int64_t word = word_bytes();
    Scalar scalar = Scalar::Ptr;
    switch (field) {
    case CoroutineField::Resume:
        at = 0;
        break;
    case CoroutineField::Destroy:
        at = word;
        break;
    case CoroutineField::Arguments:
        break;
    case CoroutineField::Size:
        at += word;
        scalar = word_scalar();
        break;
    case CoroutineField::Index:
        at += 2 * word;
        scalar = Scalar::I32;
        break;
    case CoroutineField::Destroying:
        at += 2 * word + 4;
        scalar = Scalar::I32;
        break;
    }
    return {.address = b.offset(suspending.frame, at),
            .scalar = scalar,
            .align = std::min(codegen::gen::scalar_size(scalar), word_bytes())};
}

void Lowering::call_coroutine(Symbol function, Value frame, FunctionBuilder &b)
{
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    before_call(true, b);
    (void)b.call(b.symbol_address(function.reference()), signature, &frame, 1,
                 Scalar::I32, false);
    b.unwind_to({});
}

Value Lowering::coroutine_value(Expression e, FunctionBuilder &b)
{
    CoroutineValue which = e.coroutine_value();
    switch (which.kind) {
    case CoroutineValue::Kind::None:
        break;
    case CoroutineValue::Kind::Promise:
        return b.offset(suspending.frame, int64_t{suspending.promise});
    case CoroutineValue::Kind::Awaiter:
        return awaiter;
    case CoroutineValue::Kind::Frame:
        return suspending.frame;
    case CoroutineValue::Kind::Size:
        return to_word(
            b.integer(vir::Type::I64, static_cast<int64_t>(suspending.size)),
            b);
    case CoroutineValue::Kind::This:
        return *this_value;
    case CoroutineValue::Kind::ReturnObject:
        return return_object;
    case CoroutineValue::Kind::Parameter: {
        Value at = coroutine_parameters[which.number];
        uint32_t number = 0;
        for (Parameter parameter : lowered->definition_parameters())
            if (number++ == which.number && parameter.type.as_reference())
                return b.load(pointer_place(at));
        return at;
    }
    }
    VBUG("a declared value lowered");
}

/* ---- the body ---- */

bool Lowering::coroutine_body(Function f, CoroutineLowering &out)
{
    const Context::CoroutineParts &parts = context.coroutine_parts(f);
    ObjectLayout promise = *context.layout(Type::of_class(parts.promise));
    out.promise = std::max(promise.alignment, 2 * word_bytes());
    out.fields =
        static_cast<uint32_t>((out.promise + promise.size + 7) & ~7ULL);
    OwnedBuffer name;
    SymbolName mangler(context, name.get());
    mangler.symbol(f);
    size_t length = name.size();
    common::buffer_append(name.get(), ".resume", 7);
    out.resume = back_end.defined_function(name.data(), name.size(), true);
    name.get()->n = length;
    common::buffer_append(name.get(), ".destroy", 8);
    out.destroy = back_end.defined_function(name.data(), name.size(), true);
    for (Symbol part : std::array{out.resume, out.destroy})
        code_attributes(asked_of(f), part);

    begin_function(out.resume, false);
    out.active = true;
    suspending = out;
    lowered = f;
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, signature);
    b.frame_in(out.fields + 2 * word_bytes() + 8);
    suspending.frame = b.parameter(0, Scalar::Ptr);
    suspending.final = b.label();
    suspending.leave = b.label();
    BlockLabel dispatch = b.label();
    b.branch(dispatch);
    resumptions.resize(0);
    resumptions.append(b.label());
    b.place(resumptions[0]);
    coroutine_begin(f, b);
    if (!failed)
        coroutine_try(f, b);
    if (failed)
        return false;
    b.place(suspending.leave);
    b.return_void();
    b.place(dispatch);
    OwnedArray<codegen::gen::SwitchArm> arms;
    for (uint32_t i = 1; i < resumptions.size(); i++)
        arms.append({.lo = i, .hi = i, .target = resumptions[i]});
    b.switch_on(b.load(frame_place(CoroutineField::Index, b)), resumptions[0],
                arms.data(), arms.size());
    if (!finish_body(f.where(), built, b))
        return false;
    out.size = b.frame_size();
    coroutine_destroyer(f, out);
    return !failed;
}

/* /11: "The coroutine state is destroyed when control flows off the end of the coroutine or the
   destroy member function ... of a coroutine handle that refers to the coroutine is invoked.  In
   the latter case objects with automatic storage duration that are in scope at the suspend point
   are destroyed" */
void Lowering::coroutine_destroyer(Function f, const CoroutineLowering &of)
{
    begin_function(of.destroy, false);
    suspending = of;
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    vir::Function built{};
    FunctionBuilder b = body_builder(built, signature);
    suspending.frame = b.parameter(0, Scalar::Ptr);
    b.store(frame_place(CoroutineField::Destroying, b),
            b.integer(vir::Type::I32, 1));
    call_coroutine(of.resume, suspending.frame, b);
    (void)finish_void_body(f.where(), built, b);
}

/* /13: "When a coroutine is invoked, after initializing its parameters ([expr.call]), a copy is
   created for each coroutine parameter."; then the promise object, constructed from them (/4), and
   the end of `f.resume`'s first call */
void Lowering::coroutine_begin(Function f, FunctionBuilder &b)
{
    const Context::CoroutineParts &parts = context.coroutine_parts(f);
    Value arguments = b.load(frame_place(CoroutineField::Arguments, b));
    Deallocation freed{.function = parts.released,
                       .storage = suspending.frame,
                       .size = none_value,
                       .usual = parts.released_by};
    if (parts.released_by.sized)
        freed.size = b.load(frame_place(CoroutineField::Size, b));
    live[guard_storage(freed)].unwinding_only = false;
    int64_t at = 0;
    if (f.object_class())
        this_value = b.load(pointer_place(b.offset(arguments, at)));
    for (Parameter parameter : f.definition_parameters()) {
        (void)parameter;
        at += word_bytes();
        coroutine_parameters.append(
            b.load(pointer_place(b.offset(arguments, at))));
    }
    Scope::Members variable = f.parameter_scope()->begin();
    uint32_t number = 0;
    for (Parameter parameter : f.definition_parameters()) {
        Optional<Variable> named;
        if (parameter.name) {
            named = (*variable).as_variable();
            ++variable;
        }
        uint32_t i = number++;
        Type type = parameter.type;
        ObjectLayout layout{.size = word_bytes(), .alignment = word_bytes()};
        if (!type.as_reference())
            layout = *context.layout(type);
        if (named)
            layout.alignment = std::max(layout.alignment,
                                        named->symbol_attributes().alignment);
        Value copy = block_slot(layout.size, layout.alignment, type, b);
        if (auto made = context.coroutine_copies[parts.first_copy + i]) {
            uint32_t mark = live.size();
            initialize_object(*made, copy, false, b);
            end_full_expression(mark, b);
        } else {
            b.copy(copy, layout.alignment, coroutine_parameters[i],
                   layout.alignment, layout.size);
        }
        if (failed)
            return;
        if (!type.as_reference() && !trivially_destructible(type))
            live.append({.of = type, .at = copy});
        coroutine_parameters[i] = copy;
        if (named)
            place_local(*named, copy);
    }
    Value promise = b.offset(suspending.frame, int64_t{suspending.promise});
    uint32_t mark = live.size();
    initialize_object(parts.constructed, promise, false, b);
    end_full_expression(mark, b);
    Type type = Type::of_class(parts.promise);
    if (!trivially_destructible(type))
        live.append({.of = type, .at = promise});
    BlockLabel body = b.label();
    BlockLabel begun = suspension_point(b, false);
    b.branch(suspending.leave);
    resumption(begun, body, b);
    b.place(body);
}

/* /5: "{ promise-type promise promise-constructor-arguments ; try { co_await
   promise.initial_suspend() ; function-body } catch ( ... ) { if
   (!initial-await-resume-called) throw ; promise.unhandled_exception() ; } final-suspend :
   co_await promise.final_suspend() ; }" */
void Lowering::coroutine_try(Function f, FunctionBuilder &b)
{
    const Context::CoroutineParts &parts = context.coroutine_parts(f);
    uint32_t outer = live.size();
    suspending.outer = outer;
    bool guarded = parts.unhandled_exception && back_end.exceptions();
    uint32_t region = try_regions.size();
    Place started{.address = b.slot(1, 1), .scalar = Scalar::Bool, .align = 1};
    b.store(started, b.integer(vir::Type::I32, 0));
    BlockLabel handler = b.label();
    if (guarded) {
        LiveObject marker{
            .of = none_value, .at = {}, .kind = LiveObject::Kind::Try};
        marker.action = region;
        TryRegion handlers = try_region(b);
        handlers.count = 1;
        try_regions.append(handlers);
        try_handlers.append({.type = none_value, .at = handler});
        live.append(marker);
        if (handlers.stack)
            keep_stack(b);
    }
    uint32_t mark = live.size();
    Expression resumed = await(parts.initial, b);
    b.store(started, b.integer(vir::Type::I32, 1));
    discarded(resumed, b);
    end_full_expression(mark, b);
    statement(*f.body(), b);
    if (failed)
        return;
    /* [stmt.return.coroutine]/3 (without a return_void() undefined: clang's goes on, too) */
    if (!b.is_terminated()) {
        if (parts.flows_off) {
            discarded(*parts.flows_off, b);
            end_full_expression(mark, b);
        }
        b.branch(suspending.final);
    }
    bool reached = guarded && live[outer].node != 0;
    end_scope(outer, b);
    if (reached) {
        b.place(handler);
        Value exception = b.load(pointer_place(*exception_slot));
        LiveObject handled{
            .of = none_value, .at = {}, .kind = LiveObject::Kind::Handled};
        if (context.microsoft_layout()) {
            handled.at = exception;
            handled.action = region;
            begin_microsoft_handler(handled, none_value, false, b);
        } else {
            (void)runtime_call("__cxa_begin_catch", {&exception, 1},
                               Scalar::Ptr, false, b);
            handled.throws = true;
            live.append(handled);
        }
        BlockLabel rethrown = b.label();
        BlockLabel reported = b.label();
        b.branch_if(b.load(started), reported, rethrown);
        b.place(rethrown);
        rethrow(b);
        b.place(reported);
        /* /14: "If the evaluation of the expression promise.unhandled_exception() exits via an
           exception, the coroutine is considered to be suspended at the final suspend point."
           (nothing around the handler is destroyed) */
        LiveObject body{
            .of = none_value, .at = {}, .kind = LiveObject::Kind::Body};
        unwind_nodes.append(
            {.entry = body, .outer = 0, .block = b.label(), .pad = none_value});
        unwind_nodes.append({.entry = handled,
                             .outer = unwind_nodes.size(),
                             .block = b.label(),
                             .pad = none_value});
        live[outer].node = unwind_nodes.size();
        mark = live.size();
        discarded(*parts.unhandled_exception, b);
        end_full_expression(mark, b);
        if (!b.is_terminated()) {
            destroy_live(outer, live.size(), b);
            b.branch(suspending.final);
        }
        live.resize(outer);
    }
    b.place(suspending.final);
    resumed = await(parts.final, b, true);
    discarded(resumed, b);
    end_full_expression(outer, b);
    /* "control flows off the end of the coroutine" */
    if (!b.is_terminated()) {
        destroy_live(0, live.size(), b);
        b.branch(suspending.leave);
    }
    live.resize(0);
}

/* [stmt.return.coroutine]/2: "{ S ; goto final-suspend ; }" */
void Lowering::coroutine_return(Statement s, FunctionBuilder &b)
{
    uint32_t mark = live.size();
    discarded(*s.operand(), b);
    end_full_expression(mark, b);
    if (failed || b.is_terminated())
        return;
    destroy_live(suspending.outer, live.size(), b);
    b.branch(suspending.final);
}

/* ---- suspension ---- */

/* the coroutine "is considered suspended" (/5.1): where it goes on */
BlockLabel Lowering::suspension_point(FunctionBuilder &b, bool final)
{
    BlockLabel at = b.label();
    uint32_t number = resumptions.size();
    resumptions.append(at);
    if (final) {
        suspending.last = number;
        finally_suspended(b);
    } else {
        b.store(frame_place(CoroutineField::Index, b),
                b.integer(vir::Type::I32, number));
    }
    return at;
}

/* `at`: resumed there, or destroyed */
void Lowering::resumption(BlockLabel at, BlockLabel going_on,
                          FunctionBuilder &b)
{
    b.place(at);
    BlockLabel destroyed = b.label();
    b.branch_if(b.load(frame_place(CoroutineField::Destroying, b)), destroyed,
                going_on);
    b.place(destroyed);
    destroy_live(0, live.size(), b, false, true);
    b.branch(suspending.leave);
}

void Lowering::finally_suspended(FunctionBuilder &b)
{
    b.store(frame_place(CoroutineField::Index, b),
            b.integer(vir::Type::I32, suspending.last));
    b.store(frame_place(CoroutineField::Resume, b),
            b.integer(vir::Type::Ptr, 0));
}

/* [expr.await]/5.  From the call of await_suspend on, the coroutine may be running on another
   thread, or be gone: what its evaluation makes is on the stack */
Expression Lowering::await(Expression e, FunctionBuilder &b, bool final)
{
    Expression resumed = e.argument(3);
    Value object = address(e.argument(0), b);
    awaiter = object;
    Value ready = expression(e.argument(1), b);
    if (failed)
        return resumed;
    BlockLabel suspend = b.label();
    BlockLabel going_on = b.label();
    b.branch_if(ready, going_on, suspend);
    b.place(suspend);
    BlockLabel at = suspension_point(b, final);
    {
        Restore<bool> on_stack(b.on_stack, true);
        uint32_t mark = live.size();
        Type type = e.argument(2).type();
        if (type.is_void()) {
            discarded(e.argument(2), b);
            end_full_expression(mark, b);
            if (!b.is_terminated())
                b.branch(suspending.leave);
        } else if (!type.as_class()) {
            Value suspended = expression(e.argument(2), b);
            end_full_expression(mark, b);
            b.branch_if(suspended, suspending.leave, going_on);
        } else if (e.argument_count() == 5) {
            /* "resumed ... as if by a call": by a jump, so that coroutines that resume each other
               do not use up the stack */
            Value next = expression(e.argument(4), b);
            end_full_expression(mark, b);
            Value code = b.load(pointer_place(next));
            codegen::gen::Signature signature;
            signature.parameter(Scalar::Ptr);
            b.unwind_to({});
            b.musttail_next();
            (void)b.call(code, signature, &next, 1, Scalar::I32, false);
            b.return_void();
        } else {
            refuse(e.where(), "expr.await",
                   "an await_suspend whose handle has no address()");
        }
    }
    if (failed)
        return resumed;
    resumption(at, going_on, b);
    b.place(going_on);
    keep_stack(b);
    awaiter = object;
    return resumed;
}

/* ---- the function called ---- */

/* /9: the frame allocated; its parts, `f.resume`'s first call and the result */
void Lowering::coroutine_start(FunctionBuilder &b)
{
    const Context::CoroutineParts &parts = context.coroutine_parts(*lowered);
    uint32_t mark = live.size();
    Value frame = expression(parts.allocated, b);
    end_full_expression(mark, b);
    if (failed)
        return;
    if (parts.not_allocated) {
        BlockLabel allocated = b.label();
        BlockLabel not_allocated = b.label();
        b.branch_if(b.compare(codegen::gen::Compare::Eq, frame,
                              b.integer(vir::Type::Ptr, 0), false),
                    not_allocated, allocated);
        b.place(not_allocated);
        return_statement(*parts.not_allocated, b);
        live.resize(mark);
        b.place(allocated);
    }
    suspending.frame = frame;
    Value arguments =
        b.slot(word_bytes() * (1 + uint64_t{coroutine_parameters.size()}),
               word_bytes());
    if (this_value)
        b.store(pointer_place(arguments), *this_value);
    for (uint32_t i = 0; i < coroutine_parameters.size(); i++)
        b.store(pointer_place(b.offset(arguments, int64_t{word_bytes()} *
                                                      (1 + int64_t{i}))),
                coroutine_parameters[i]);
    b.store(frame_place(CoroutineField::Resume, b),
            b.symbol_address(suspending.resume.reference()));
    b.store(frame_place(CoroutineField::Destroy, b),
            b.symbol_address(suspending.destroy.reference()));
    b.store(frame_place(CoroutineField::Arguments, b), arguments);
    b.store(frame_place(CoroutineField::Size, b),
            to_word(b.integer(vir::Type::I64,
                              static_cast<int64_t>(suspending.size)),
                    b));
    b.store(frame_place(CoroutineField::Index, b),
            b.integer(vir::Type::I32, 0));
    b.store(frame_place(CoroutineField::Destroying, b),
            b.integer(vir::Type::I32, 0));
    call_coroutine(suspending.resume, frame, b);
    live.append({.of = none_value,
                 .at = frame,
                 .kind = LiveObject::Kind::Coroutine,
                 .unwinding_only = true});
    coroutine_result(live.size() - 1, b);
}

/* /7: "The expression promise.get_return_object() is used to initialize the glvalue result or
   prvalue result object of a call to a coroutine.  The call to get_return_object is sequenced
   before the call to initial_suspend and is invoked at most once."  From then on the coroutine
   owns itself: live[unreturned] is no more */
void Lowering::coroutine_result(uint32_t unreturned, FunctionBuilder &b)
{
    const Context::CoroutineParts &parts = context.coroutine_parts(*lowered);
    uint32_t mark = live.size();
    Type type = parts.return_object.type();
    if (parts.converted) {
        ObjectLayout layout = *context.layout(type);
        return_object =
            b.slot(layout.size, layout.alignment, INT64_MIN, slot_holds(type));
        initialize(type, parts.return_object, return_object, false, b,
                   layout.alignment, false);
        end_full_expression(mark, b);
        retire(unreturned);
        if (!trivially_destructible(type))
            live.append({.of = type, .at = return_object});
        call_coroutine(suspending.resume, suspending.frame, b);
        return_statement(*parts.converted, b);
        return;
    }
    if (returned.aggregate) {
        const Passing &p = returned.passing;
        Value at = result_object.value_or(Value{});
        if (!result_object)
            at = temporary(lowered->return_type(), b);
        initialize_object(parts.return_object, at, false, b);
        end_full_expression(mark, b);
        retire(unreturned);
        constructed(lowered->return_type(), at);
        call_coroutine(suspending.resume, suspending.frame, b);
        std::array<Value, 4> pieces{};
        if (p.kind == Passing::Kind::Registers)
            b.load_pieces(p, at, p.align, pieces.data());
        leave(b);
        if (!failed)
            return_class(p, pieces.data(), b);
        return;
    }
    Value value;
    bool nothing = lowered->return_type().is_void();
    if (nothing)
        discarded(parts.return_object, b);
    else
        value = initial_value(lowered->return_type(), parts.return_object, b);
    end_full_expression(mark, b);
    retire(unreturned);
    call_coroutine(suspending.resume, suspending.frame, b);
    leave(b);
    if (failed)
        return;
    if (nothing)
        b.return_void();
    else
        b.return_scalar(value, *scalar_of(lowered->return_type()));
}

} // namespace cplusplus::sema2

} // extern "C++"
