/*
 * lower-calls.cpp: calls, the prelude's intrinsics and derives, and the
 * macros that write.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* ---- calls ---- */

/* an argument in memory is copied to the stack by the call itself (System V's
   on x86-64); elsewhere its address is passed, and what is called has it */
bool FunctionLowering::call_copies() const
{
    return unit.architecture() == "x86_64" && !crate.object.is_windows();
}

/* The arguments of a tail call whose addresses are passed (AAPCS64, Windows
   x64): the memory that they are in goes with this function's frame, so they
   are copied to that of its own ones, which its caller made for it alone.  The
   two have the same signature, and no argument is in that memory (receive
   copies from it).  In System V's on x86-64 the back end does so */
void FunctionLowering::pass_in_own(List<Type *> parameters,
                                   OwnedArray<Value> &pieces)
{
    if (call_copies())
        return;
    size_t at = pieces.size();
    for (uint32_t i = parameters.count; i-- > 0;) {
        Type *t = parameters[i];
        const Form form = form_of(t);
        if (form == Form::Nothing)
            continue;
        uint32_t taken = 1;
        if (form == Form::Memory) {
            const Passing passing = crate.passing_of(t, false);
            if (passing.kind == Passing::Kind::Registers)
                taken = passing.pieces;
        }
        at -= taken;
        if (!incoming[i].id)
            continue;
        const Layout &layout = program.layout_of(t);
        b.copy(incoming[i], layout.align, pieces[at], layout.align,
               layout.size);
        pieces[at] = incoming[i];
    }
}

/* unnamed: the arguments for a variadic function's ... */
Value FunctionLowering::call(Value callee, List<Type *> parameters,
                             Type *returned, const Value *arguments, Value into,
                             const OwnedArray<Expression *> *unnamed,
                             bool may_panic)
{
    Signature signature;
    OwnedArray<Value> pieces;
    crate.add_result(signature, returned);
    Form returned_form = form_of(returned);
    Passing result_passing;
    if (returned_form == Form::Memory) {
        result_passing = crate.passing_of(returned, true);
        if (!into.id)
            into = slot_of(returned);
        if (result_passing.kind == Passing::Kind::Result)
            pieces.push_back(into);
    }
    for (uint32_t i = 0; i < parameters.count; i++) {
        Type *t = parameters[i];
        crate.add_parameter(signature, t, false);
        switch (form_of(t)) {
        case Form::Nothing:
            break;
        case Form::Scalar:
            pieces.push_back(b.to_piece(arguments[i], scalar_of(*t)));
            break;
        case Form::Memory: {
            Passing passing = crate.passing_of(t, false);
            if (passing.kind != Passing::Kind::Registers) {
                pieces.push_back(arguments[i]);
                break;
            }
            std::array<Value, 4> loaded;
            b.load_pieces(passing, arguments[i], program.layout_of(t).align,
                          loaded.data());
            for (uint32_t k = 0; k < passing.pieces; k++)
                pieces.push_back(loaded[k]);
            break;
        }
        }
    }
    if (unnamed) {
        signature.variadic();
        for (Expression *e : *unnamed) {
            Scalar s = scalar_of(*used_type(e));
            signature.parameter(s, true);
            pieces.push_back(b.to_piece(evaluate(e), s));
        }
    }
    if (crate.object.is_windows())
        signature.microsoft();
    const auto count = pieces.size();
    if (becomes_next) {
        becomes_next = false;
        drop_scheduled(0, scheduled.size());
        pass_in_own(parameters, pieces);
        b.musttail_next();
    } else if (may_panic) {
        b.unwind_to(unwinds_to());
    }
    if (returned_form == Form::Memory) {
        std::array<Value, 4> results;
        b.call(callee, signature, pieces.data(), count, &result_passing,
               results.data());
        b.unwind_to({});
        if (result_passing.kind == Passing::Kind::Registers)
            b.store_pieces(result_passing, into,
                           program.layout_of(returned).align, results.data());
        return into;
    }
    if (returned_form == Form::Scalar) {
        Scalar s = scalar_of(*returned);
        const Value made =
            b.call(callee, signature, pieces.data(), count, s, true);
        b.unwind_to({});
        return b.from_piece(made, s);
    }
    b.call(callee, signature, pieces.data(), count, Scalar::I32, false);
    b.unwind_to({});
    if (returned->is(Type::Kind::Never))
        b.trap();
    return {};
}

/* core::mem's size_of::<T> and align_of::<T>, whose value is known here: a copy
   of so many bytes is no call then */
bool FunctionLowering::is_measure(const Type &definition) const
{
    const Name name = definition.function->name;
    return definition.arguments.count == 1 && !definition.function->impl &&
           !definition.function->trait &&
           (unit.is_named(name, "size_of") || unit.is_named(name, "align_of"));
}

Value FunctionLowering::measured(const Type &definition)
{
    const Layout &layout = program.layout_of(definition.arguments[0]);
    if (unit.is_named(definition.function->name, "align_of"))
        return size_constant(layout.align);
    return size_constant(layout.size);
}

/* copy_nonoverlapping::<T>(from, to, count) of a size that is known and small,
   without a call.  False: it is not */
bool FunctionLowering::copy_known(Type *t, const Value *arguments)
{
    constexpr uint64_t most = 128;
    const Layout &layout = program.layout_of(t);
    uint64_t count = 0;
    if (!b.constant_bits(arguments[2], count) || count > most ||
        count * layout.size > most)
        return false;
    constexpr uint64_t wide = 32;
    if (count * layout.size == wide &&
        lane_registers().copy({.address = arguments[1], .align = layout.align},
                              {.address = arguments[0], .align = layout.align},
                              wide))
        return true;
    b.copy(arguments[1], layout.align, arguments[0], layout.align,
           count * layout.size);
    return true;
}

Value FunctionLowering::square_root(const Type *t, Value v)
{
    if (t->is_quad())
        return call_prelude("__quad_root", &v);
    if (!t->is_half())
        return b.square_root(v);
    return half_of_float(b.square_root(single_of_half(v)), Scalar::F32);
}

/* sinf16(x) and its like: C's sin, of f64 */
Value FunctionLowering::call_c_with_halves(Type *definition,
                                           const Value *arguments)
{
    const SignatureTypes types_of = program.signature_of(definition);
    Signature signature;
    signature.result(Scalar::F64);
    OwnedArray<Value> given;
    for (uint32_t i = 0; i < types_of.parameters.count; i++) {
        Type *t = types_of.parameters[i];
        Scalar s = scalar_of(*t);
        Value v = arguments[i];
        if (t->is_half()) {
            v = b.convert(single_of_half(v), Scalar::F32, Scalar::F64);
            s = Scalar::F64;
        }
        signature.parameter(s);
        given.push_back(v);
    }
    if (crate.object.is_windows())
        signature.microsoft();
    return half_of_float(
        b.call(b.symbol_address(crate.called_symbol(definition)), signature,
               given.data(), given.size(), Scalar::F64, true),
        Scalar::F64);
}

Value FunctionLowering::call_function(Type *definition, const Value *arguments,
                                      Value into)
{
    if (definition->function->intrinsic != Intrinsic::None)
        return intrinsic(definition, arguments, into);
    if (!definition->function->body && definition->function->link_name &&
        is_llvm_function(unit, *definition->function))
        return call_llvm(definition, arguments, into);
    if (definition->function->is_c && definition->function->module->in_core &&
        definition->arguments.empty() &&
        TypeTable::known(program.signature_of(definition).result)->is_half())
        return call_c_with_halves(definition, arguments);
    if (definition->function->parameters.count == 0 &&
        definition->function->module->in_core && is_measure(*definition))
        return measured(*definition);
    /* (core's own calls: a program's are checked by the function) */
    if (definition->function->parameters.count == 3 &&
        definition->function->module->in_core && instance &&
        instance->function && instance->function->module->in_core &&
        !definition->function->impl &&
        unit.is_named(definition->function->name, "copy_nonoverlapping") &&
        copy_known(definition->arguments[0], arguments))
        return {};
    if (program.is_through_table(*definition))
        return call_dispatched(definition, arguments, into);
    if (program.is_callable_without_impl(definition)) {
        std::array<Value, 3> given = {arguments[0], arguments[1], {}};
        if (program.takes_value(*definition->function)) {
            Type *of = definition->arguments[0];
            given[0] = spill(of, given[0]);
            if (form_of(of) == Form::Nothing)
                given[0] = make_slot(1, 1);
        }
        SignatureTypes own = program.callable_signature(definition);
        const bool is_tracked = program.is_tracked(definition);
        if (is_tracked) {
            given[2] = location();
            own.parameters = with_location(program, own.parameters);
        }
        return call(
            b.symbol_address(crate.callable_symbol(definition, is_tracked)),
            own.parameters, own.result, given.data(), into, nullptr);
    }
    SignatureTypes signature = program.lowered_signature(definition);
    const Value callee = b.symbol_address(crate.called_symbol(definition));
    if (!program.is_tracked(definition))
        return call(callee, signature.parameters, signature.result, arguments,
                    into, nullptr, definition->function->may_unwind());
    OwnedArray<Value> given;
    for (uint32_t i = 0; i < signature.parameters.count; i++)
        given.push_back(arguments[i]);
    given.push_back(location());
    return call(callee, with_location(program, signature.parameters),
                signature.result, given.data(), into, nullptr,
                definition->function->may_unwind());
}

Value FunctionLowering::call_prelude(const char *name, const Value *arguments,
                                     Value into)
{
    Function *f = program.prelude_function(name);
    return call_function(types.definition(f, {}), arguments, into);
}

/* f(a), of a closure or references to one */
Value FunctionLowering::call_closure(Expression *e, Value into)
{
    Type *t = nullptr;
    Reached at = reach_through(e->left, e->peeled, t);
    if (e->copies_callee && form_of(t) != Form::Nothing) {
        Value copy = slot_of(t);
        store(t, copy, load(t, at.address));
        at.address = copy;
    }
    SignatureTypes signature = program.closure_signature(t);
    OwnedArray<Value> arguments;
    if (!t->closure->captures.empty())
        arguments.push_back(at.address);
    /* f(), which is called once: it is gone */
    const bool is_moved =
        e->calls_by == Use::Move && !e->peeled && program.needs_drop(t);
    if (is_moved)
        at.address = aligned(t, at.address, packed_around(*e->left));
    else if (!e->peeled && !e->copies_callee && e->calls_by != Use::Move)
        require_aligned(*e->left);
    if (is_moved)
        move_out(e->left);
    const size_t first = scheduled.size();
    if (is_moved)
        hold(*e, t, at.address);
    evaluate_arguments(*e, e->items, arguments);
    if (program.is_tracked_closure(*t)) {
        if (e->calls_reference)
            arguments.push_back(
                b.symbol_address(crate.location_symbol(referring())));
        else
            arguments.push_back(location());
        signature.parameters = with_location(program, signature.parameters);
    }
    consume(first);
    /* (one that is called once drops itself) */
    const size_t callee = scheduled.size();
    if (is_moved && t->closure->use != Use::Move)
        own(t, at.address);
    const Value made =
        call(b.symbol_address(crate.closure_symbol(t)), signature.parameters,
             signature.result, arguments.data(), into, nullptr);
    end_scope(callee);
    return made;
}

/* e only looks at something: no place is given another value */
static bool is_quiet(const Expression &e)
{
    using Kind = Expression::Kind;
    return e.adjustment == Adjustment::None &&
           (e.kind == Kind::Path || e.kind == Kind::Integer ||
            e.kind == Kind::Bool || e.kind == Kind::Character);
}

/* whether the value of items[at], an argument, is passed from the place that it
   is in: nothing changes that before the call, and either the call copies it
   or it has moved away, so that what is called may do what it likes there */
bool FunctionLowering::may_stay(const Expression &call,
                                const List<Expression *> &items, uint32_t at)
{
    const Expression &e = *items[at];
    if (e.adjustment != Adjustment::None || !CrateLowering::is_place(e) ||
        resumption.frame.id || &call == becomes || program.meets_packed)
        return false;
    Type *t = used_type(&e);
    if (program.unsized_tail(t) || form_of(t) != Form::Memory ||
        !is_large(program.layout_of(t).size))
        return false;
    for (uint32_t i = at + 1; i < items.count; i++)
        if (!is_quiet(*items[i]))
            return false;
    if (!call.callee)
        return false;
    switch (call.callee->function->intrinsic) {
    case Intrinsic::None:
        break;
    case Intrinsic::Store:
    case Intrinsic::StoreInBox:
        return true;
    default:
        return false;
    }
    return call_copies() ||
           (e.kind == Expression::Kind::Path && e.local && !program.is_copy(t));
}

/* each is dropped if another one leaves the function; the caller consumes
   them */
void FunctionLowering::evaluate_arguments(const Expression &of,
                                          const List<Expression *> &items,
                                          OwnedArray<Value> &out)
{
    for (uint32_t i = 0; i < items.count; i++) {
        Expression *item = items[i];
        if (may_stay(of, items, i))
            passed = item;
        out.push_back(evaluate(item));
        passed = nullptr;
        hold(of, used_type(item), out[out.size() - 1]);
    }
}

/* f(a), of a type that has an impl of the Fn traits: core's own do.  The
   arguments are one tuple */
Value FunctionLowering::call_callable(Expression *e, Value into)
{
    Type *t = used_type(e->left);
    const size_t first = scheduled.size();
    Reached at;
    Value moved;
    /* (make()(): what is called is the call's own) */
    if (e->calls_by == Use::Move && !e->peeled &&
        !CrateLowering::is_place(*e->left)) {
        moved = evaluate(e->left);
        hold(*e, t, moved);
    } else {
        at = reach_through(e->left, e->peeled, t);
    }
    const Trait *trait = program.call_shared_trait;
    if (e->calls_by == Use::Write)
        trait = program.call_mutable_trait;
    else if (e->calls_by == Use::Move)
        trait = program.call_trait;
    if (e->more().async_call)
        trait = e->more().async_call;
    OwnedArray<Type *> elements;
    for (const Expression *item : e->items)
        elements.push_back(used_type(item));
    Type *tuple = types.tuple(unit.pool.list(elements));
    const Value given = slot_of(tuple);
    for (uint32_t i = 0; i < e->items.count; i++) {
        const FieldLayout &field = program.layout_of(tuple).variants[0][i];
        const Value to = b.offset(given, static_cast<int64_t>(field.offset));
        store(field.type, to, evaluate(e->items[i]));
        hold(*e, field.type, to);
    }
    consume(first);
    std::array<Value, 2> arguments = {at.address, {}};
    if (t->is(Type::Kind::Object))
        arguments[0] = reference_to(at, {});
    else if (moved.id) {
        arguments[0] = moved;
    } else if (e->calls_by == Use::Move) {
        arguments[0] = load(t, at.address);
        if (program.needs_drop(t) && !can_move(*e->left))
            refuse_move(e->left->at);
        if (program.needs_drop(t) && !e->peeled)
            move_out(e->left);
    }
    arguments[1] = load(tuple, given);
    const std::array<Type *, 2> of = {t, tuple};
    Type *called =
        types.definition(trait->functions[0], unit.pool.list(of.data(), 2));
    if (e->more().async_call && !program.implementation_of(called))
        return call_function(called, arguments.data(), into);
    if (!t->is(Type::Kind::Object))
        called = program.implementation_of(called);
    /* (core's `impl FnMut for &mut Drain`: what is called is the reference) */
    if (!called && e->peeled) {
        Type *reference = types.reference(t, e->calls_by == Use::Write);
        arguments[0] = spill(reference, reference_to(at, {}));
        const std::array<Type *, 2> by = {reference, tuple};
        called = program.implementation_of(types.definition(
            trait->functions[0], unit.pool.list(by.data(), 2)));
    }
    VCHECK(called);
    return call_function(called, arguments.data(), into);
}

/* the places it captures, or where they are */
Value FunctionLowering::evaluate_closure(Expression *e, Value into)
{
    Type *t = e->type;
    if (makes_once && e->has_parameters_of && t->closure->outer == instance)
        t = instance->closure->once;
    crate.closure_symbol(t);
    if (t->closure->captures.empty() && !t->is_coroutine())
        return {};
    if (!into.id)
        into = slot_of(t);
    const ClosureType &c = *t->closure;
    const Layout &layout = program.layout_of(t);
    for (uint32_t i = 0; i < c.captures.count; i++) {
        const Capture &capture = c.captures[i];
        Value at =
            b.offset(into, static_cast<int64_t>(layout.variants[0][i].offset));
        const Reached from = reach_captured(capture);
        if (capture.is_reference)
            store(capture.type, at, reference_to(from, {}));
        else
            store(capture.type, at, load(capture.type, from.address));
        if (!capture.is_reference && program.needs_drop(capture.type))
            moved_from(owned_capture(capture, false));
    }
    if (t->is_coroutine())
        store_scalar(t->closure->state_scalar,
                     b.offset(into, static_cast<int64_t>(c.state)),
                     b.integer(vir::Type::I32, 0));
    return into;
}

const Capture *FunctionLowering::capture_of(const Local *local,
                                            const PlaceStep *steps,
                                            size_t count, uint32_t &used) const
{
    if (!captured)
        return nullptr;
    for (const Capture &c : *captured) {
        used = 0;
        while (c.local == local && used < c.steps.count && used < count &&
               c.steps[used].leads_as(steps[used]))
            used++;
        if (c.local == local && used == c.steps.count)
            return &c;
    }
    return nullptr;
}

Local *FunctionLowering::held_place(const Expression &e, uint32_t peeled)
{
    if (!captured)
        return nullptr;
    OwnedArray<PlaceStep> steps;
    const Local *local = place_of(program, e, peeled, steps);
    uint32_t used = 0;
    if (!local || steps.empty())
        return nullptr;
    const Capture *c = capture_of(local, steps.data(), steps.size(), used);
    if (!c || used != steps.size())
        return nullptr;
    return c->held;
}

Value FunctionLowering::held_reference(const Expression &e, uint32_t peeled)
{
    if (const Local *held = held_place(e, peeled))
        return reference_to(held_at(*held), {});
    return {};
}

Value FunctionLowering::captured_whole(const Expression &e)
{
    if (!captured || !e.is_whole())
        return {};
    OwnedArray<PlaceStep> steps;
    Local *local = place_of(program, e, 0, steps);
    uint32_t used = 0;
    if (!local || capture_of(local, steps.data(), steps.size(), used))
        return {};
    for (const Capture &c : *captured) {
        used = 0;
        while (c.local == local && used < c.steps.count &&
               used < steps.size() && c.steps[used].leads_as(steps[used]))
            used++;
        if (c.local != local || used != steps.size())
            continue;
        Type *t = TypeTable::known(e.type);
        int64_t offset = 0;
        bool is_beside = true;
        for (; used < c.steps.count; used++) {
            is_beside = is_beside && !c.steps[used].is_dereference;
            if (is_beside)
                offset +=
                    static_cast<int64_t>(program.layout_of(t)
                                             .variants[0][c.steps[used].field]
                                             .offset);
            t = TypeTable::known(c.steps[used].type);
        }
        if (is_beside)
            return b.offset(held_at(*c.held).address, -offset);
    }
    /* (the pattern asks nothing of it: any address does) */
    if (local->slot_of != self)
        static_cast<void>(local_slot(local));
    return {};
}

Local *FunctionLowering::held_field(const Expression &base, uint32_t field)
{
    if (!captured || !base.is_whole())
        return nullptr;
    OwnedArray<PlaceStep> steps;
    const Local *local = place_of(program, base, 0, steps);
    uint32_t used = 0;
    if (!local || capture_of(local, steps.data(), steps.size(), used))
        return nullptr;
    steps.push_back({.field = field});
    const Capture *c = capture_of(local, steps.data(), steps.size(), used);
    if (!c)
        return nullptr;
    return c->held;
}

bool FunctionLowering::is_parted(const Expression &e)
{
    if (!captured || !e.is_whole())
        return false;
    OwnedArray<PlaceStep> steps;
    const Local *local = place_of(program, e, 0, steps);
    uint32_t used = 0;
    if (!local || capture_of(local, steps.data(), steps.size(), used))
        return false;
    bool found = false;
    for (const Capture &c : *captured) {
        used = 0;
        while (c.local == local && used < c.steps.count &&
               used < steps.size() && c.steps[used].leads_as(steps[used]))
            used++;
        found = found ||
                (c.local == local && used == steps.size() && !c.is_reference);
    }
    return found;
}

void FunctionLowering::find_parts(const Expression &e, Pattern *p,
                                  OwnedArray<HeldPart> &out)
{
    OwnedArray<PlaceStep> steps;
    const Local *local = place_of(program, e, 0, steps);
    find_parts(local, steps, p, used_type(&e), out);
}

/* (as CaptureWalk::capture_parts() went through p) */
void FunctionLowering::find_parts(const Local *local,
                                  OwnedArray<PlaceStep> &steps, Pattern *p,
                                  Type *t, OwnedArray<HeldPart> &out)
{
    if (takes_nothing(p))
        return;
    uint32_t used = 0;
    if (const Capture *c =
            capture_of(local, steps.data(), steps.size(), used)) {
        out.push_back({.pattern = p, .type = t, .held = c->held});
        return;
    }
    if (!is_apart(p))
        VBUG("a pattern asks for what its closure has not");
    for (const FieldPattern &f : p->fields) {
        Type *of = program.layout_of(t).variants[0][f.position].type;
        steps.push_back({.field = f.position, .type = of});
        find_parts(local, steps, f.pattern, of, out);
        steps.pop_back();
    }
}

Reached FunctionLowering::reach_captured(const Capture &c)
{
    uint32_t at = 0;
    Type *t = c.local->type;
    Reached place;
    if (const Capture *own =
            capture_of(c.local, c.steps.items, c.steps.count, at)) {
        t = own->held->type;
        place = held_at(*own->held);
    } else {
        at = 0;
        place.address = local_slot(c.local);
    }
    for (; at < c.steps.count; at++) {
        const PlaceStep &step = c.steps[at];
        Type *to = nullptr;
        if (!step.is_dereference) {
            to = program.layout_of(t).variants[0][step.field].type;
            place = field_of(t, place, step.field);
        } else {
            Value v;
            if (program.is_box(*t)) {
                to = t->arguments[0];
                v = box_pointer(t, place.address);
            } else {
                to = t->element;
                v = load(t, place.address);
            }
            place = {.address = v};
            if (program.unsized_tail(to))
                place = open_fat(v);
        }
        t = to;
    }
    return place;
}

Owned *FunctionLowering::owned_capture(const Capture &c, bool make)
{
    uint32_t at = 0;
    Owned *place = nullptr;
    if (const Capture *own =
            capture_of(c.local, c.steps.items, c.steps.count, at)) {
        place = owned_local(own->held, make);
    } else {
        at = 0;
        place = owned_local(c.local, make);
    }
    for (; place && at < c.steps.count; at++) {
        if (make)
            place = make_part(*place, Owned::Kind::Field, 0, c.steps[at].field);
        else
            place = find_part(*place, Owned::Kind::Field, 0, c.steps[at].field);
    }
    return place;
}

/* the arguments of the call are made.  That of a `become`: its frame takes the
   place of this one */
void FunctionLowering::end_before(const Expression *call)
{
    becomes_next = call == becomes;
    if (becomes_next)
        becomes = nullptr;
}

Value FunctionLowering::evaluate_call(Expression *e, Value into)
{
    if (e->variant)
        return evaluate_parts(e, into);
    if (e->more().assembly)
        return evaluate_assembly(*e, into);
    if (!e->callee) {
        if (e->more().async_call)
            return call_callable(e, into);
        const Type *t = e->left->type;
        for (uint32_t i = 0; i < e->peeled; i++)
            t = t->element;
        if (t->is(Type::Kind::Closure))
            return call_closure(e, into);
        if (t->is(Type::Kind::Adt) || t->is(Type::Kind::Object))
            return call_callable(e, into);
    }
    OwnedArray<Value> arguments;
    OwnedArray<Expression *> unnamed;
    if (!e->callee) {
        const size_t first = scheduled.size();
        Value callee = evaluate(e->left);
        Type *t = used_type(e->left);
        if (t->convention.is_c)
            crate.require_narrow(
                e->at, {.parameters = t->arguments, .result = t->element});
        const uint32_t named = std::min(e->items.count, t->arguments.count);
        evaluate_arguments(*e, {.items = e->items.items, .count = named},
                           arguments);
        consume(first);
        for (uint32_t i = named; i < e->items.count; i++)
            unnamed.push_back(e->items[i]);
        const OwnedArray<Expression *> *rest = nullptr;
        if (t->convention.is_variadic)
            rest = &unnamed;
        end_before(e);
        return call(callee, t->arguments, t->element, arguments.data(), into,
                    rest, !t->convention.is_c || t->convention.is_unwinding);
    }
    const Function &f = *e->callee->function;
    if (!crate.has_good_immediate(*e->callee)) {
        crate.refuse_immediate(e->at);
        return anything(e->type, into);
    }
    const size_t first = scheduled.size();
    const size_t since = slots.size();
    const uint32_t named = std::min(e->items.count, f.parameters.count);
    evaluate_arguments(*e, {.items = e->items.items, .count = named},
                       arguments);
    consume(first);
    for (uint32_t i = named; i < e->items.count; i++)
        unnamed.push_back(e->items[i]);
    calling = e->at;
    end_before(e);
    if (!f.is_variadic) {
        call_made = e;
        const Value made = call_function(e->callee, arguments.data(), into);
        call_made = nullptr;
        release_arguments(since, e->callee, arguments, made);
        return made;
    }
    return call_variadic(e->callee, arguments.data(), unnamed, into);
}

/* f(a, ..) of a function with `...`, the arguments for which are `unnamed` */
Value FunctionLowering::call_variadic(Type *callee, const Value *arguments,
                                      const OwnedArray<Expression *> &unnamed,
                                      Value into)
{
    const SignatureTypes signature = program.lowered_signature(callee);
    return call(b.symbol_address(crate.called_symbol(callee)),
                signature.parameters, signature.result, arguments, into,
                &unnamed, callee->function->may_unwind());
}

Value FunctionLowering::evaluate_method_call(Expression *e, Value into)
{
    OwnedArray<Value> arguments;
    const size_t first = scheduled.size();
    const size_t since = slots.size();
    if (!e->borrows && !e->peeled) {
        arguments.push_back(evaluate(e->left));
        hold(*e, used_type(e->left), arguments[0]);
    } else if (e->borrows && !e->peeled) {
        Value receiver = borrow(e->left, e->borrows_mutable, {});
        if (e->unsizes)
            receiver = make_fat(receiver,
                                size_constant(used_type(e->left)->length), {});
        arguments.push_back(receiver);
    } else {
        Type *t = nullptr;
        Reached at;
        if (e->borrows && !e->borrows_mutable)
            at = reach_shared(e->left, e->peeled, t);
        else
            at = reach_through(e->left, e->peeled, t);
        if (e->borrows) {
            if (!e->unsizes && !program.unsized_tail(t))
                at.length = {};
            arguments.push_back(reference_to(at, {}));
        } else {
            if (program.needs_drop(t))
                refuse_move(e->left->at);
            Value v = load(t, at.address);
            if (form_of(t) == Form::Memory) {
                Value copied = slot_of(t);
                store(t, copied, v);
                v = copied;
            }
            arguments.push_back(v);
        }
    }
    const Function &f = *e->callee->function;
    const uint32_t named = std::min(e->items.count, f.parameters.count - 1);
    evaluate_arguments(*e, {.items = e->items.items, .count = named},
                       arguments);
    consume(first);
    calling = e->at;
    end_before(e);
    if (f.is_variadic) {
        OwnedArray<Expression *> unnamed;
        for (uint32_t i = named; i < e->items.count; i++)
            unnamed.push_back(e->items[i]);
        return call_variadic(e->callee, arguments.data(), unnamed, into);
    }
    const Value made = call_function(e->callee, arguments.data(), into);
    release_arguments(since, e->callee, arguments, made);
    return made;
}

/* ---- intrinsics ---- */

/* the prelude's generic function of the name, for definition's result */
Value FunctionLowering::call_generic(const char *name, Type *definition,
                                     const Value *arguments, Value into)
{
    return call_generic_of(name, program.signature_of(definition).result,
                           arguments, into);
}

Value FunctionLowering::call_generic_of(const char *name, Type *t,
                                        const Value *arguments, Value into)
{
    Function *f = program.prelude_function(name);
    return call_function(types.definition(f, unit.pool.list(&t, 1)), arguments,
                         into);
}

/* whether x op y overflows, or (core's) what is left and whether */
Value FunctionLowering::overflowing(Binary op, Type *definition,
                                    const Value *arguments, Value into)
{
    Type *t = definition->arguments[0];
    Value overflows;
    Value v = integer_arithmetic(op, t, arguments[0], arguments[1], &overflows);
    Type *both = program.signature_of(definition).result;
    if (!both->is(Type::Kind::Tuple))
        return overflows;
    if (!into.id)
        into = slot_of(both);
    const List<FieldLayout> &fields = program.layout_of(both).variants[0];
    store(t, b.offset(into, static_cast<int64_t>(fields[0].offset)), v);
    store_scalar(Scalar::Bool,
                 b.offset(into, static_cast<int64_t>(fields[1].offset)),
                 overflows);
    return into;
}

/* core's rotate_left(x, n), whose n is a u32 since 1.80 */
Value FunctionLowering::rotated(const char *name, Type *definition,
                                const Value *arguments)
{
    Type *t = definition->arguments[0];
    const std::array<Value, 2> given = {
        arguments[0],
        convert_number(arguments[1],
                       program.signature_of(definition).parameters[1], t)};
    return call_generic(name, definition, given.data(), {});
}

/* |x| of a float, without its sign's bit */
Value FunctionLowering::absolute(Type *t, Value x)
{
    constexpr uint32_t single = 32;
    Scalar s = Scalar::U64;
    int64_t mask = INT64_MAX;
    if (t->bits == single) {
        s = Scalar::U32;
        mask = INT32_MAX;
    }
    if (t->is_half())
        return combine(Binary::And, x, b.integer(x.type, INT16_MAX));
    if (t->is_quad())
        return quad_with_sign(Binary::And, x);
    const Value at = spill(t, x);
    const Value bits = load_scalar(s, at);
    store_scalar(s, at, combine(Binary::And, bits, b.integer(bits.type, mask)));
    return load(t, at);
}

Value FunctionLowering::swap_bytes(Type *t, Value x)
{
    if (t->is_wide())
        return make_wide({.low = b.bits(vir::Op::Bswap, wide_word(x, 1), 0),
                          .high = b.bits(vir::Op::Bswap, wide_word(x, 0), 0)});
    constexpr uint32_t word_bits = 64;
    const Scalar s = scalar_of(*t);
    Value swapped = b.bits(vir::Op::Bswap, b.convert(x, s, Scalar::U64), 0);
    return b.convert(
        combine(Binary::Shr, swapped, size_constant(word_bits - t->bits)),
        Scalar::U64, s);
}

/* size bytes, whose reads or writes are volatile; align: of what is */
void FunctionLowering::copy_volatile(Value to, Value from, uint64_t size,
                                     uint32_t align, bool is_read)
{
    static constexpr auto pieces =
        std::to_array({Scalar::U64, Scalar::U32, Scalar::U16, Scalar::U8});
    uint64_t at = 0;
    for (const Scalar piece : pieces) {
        const uint32_t wide = codegen::gen::scalar_size(piece);
        for (; at + wide <= size; at += wide) {
            const auto offset = static_cast<int64_t>(at);
            const Value v = b.load({.address = b.offset(from, offset),
                                    .scalar = piece,
                                    .align = std::min(align, wide),
                                    .is_volatile = is_read});
            b.store({.address = b.offset(to, offset),
                     .scalar = piece,
                     .align = std::min(align, wide),
                     .is_volatile = !is_read},
                    v);
        }
    }
}

Value FunctionLowering::volatile_access(Intrinsic which, Type *t,
                                        const Value *arguments, Value into)
{
    const bool is_read = which == Intrinsic::LoadVolatile ||
                         which == Intrinsic::LoadVolatileUnaligned;
    const Layout &layout = program.layout_of(t);
    uint32_t align = alignment(layout.align);
    if (which == Intrinsic::LoadVolatileUnaligned ||
        which == Intrinsic::StoreVolatileUnaligned)
        align = 1;
    switch (form_of(t)) {
    case Form::Nothing:
        return {};
    case Form::Scalar: {
        const codegen::gen::Place place{.address = arguments[0],
                                        .scalar = scalar_of(*t),
                                        .align = align,
                                        .is_volatile = true};
        if (is_read)
            return b.load(place);
        b.store(place, arguments[1]);
        return {};
    }
    case Form::Memory:
        break;
    }
    if (!is_read) {
        copy_volatile(arguments[0], arguments[1], layout.size, align, false);
        return {};
    }
    if (!into.id)
        into = slot_of(t);
    copy_volatile(into, arguments[0], layout.size, align, true);
    return into;
}

/* a vector or a number at any address */
Value FunctionLowering::unaligned(Intrinsic which, Type *t,
                                  const Value *arguments, Value into)
{
    const bool is_load = which == Intrinsic::LoadUnaligned;
    if (form_of(t) == Form::Scalar) {
        const codegen::gen::Place place{
            .address = arguments[0], .scalar = scalar_of(*t), .align = 1};
        if (is_load)
            return b.load(place);
        b.store(place, arguments[1]);
        return {};
    }
    const Layout &layout = program.layout_of(t);
    vir::Type vector = vir::Type::I64x2;
    if (layout.size == vir::type_size(vir::Type::I64x4))
        vector = vir::Type::I64x4;
    if (!is_load) {
        b.store_vector(arguments[0],
                       b.load_vector(arguments[1], vector, layout.align), 1);
        return {};
    }
    if (!into.id)
        into = slot_of(t);
    b.store_vector(into, b.load_vector(arguments[0], vector, 1), layout.align);
    return into;
}

/* the instruction that the function in extern "x86" is named after */
Value FunctionLowering::instruction(const Type &definition,
                                    const Value *arguments, Value into)
{
    const Function &f = *definition.function;
    Type *t = definition.arguments[0];
    const Layout &layout = program.layout_of(t);
    std::array<char, 16> name{};
    VCHECK(static_cast<size_t>(unit.length_of(f.name)) < name.size());
    memcpy(name.data(), unit.text_of(f.name),
           static_cast<size_t>(unit.length_of(f.name)));
    const std::string_view mnemonic = name.data();
    vir::Type vector = vir::Type::I64x2;
    if (layout.size == vir::type_size(vir::Type::I64x4))
        vector = vir::Type::I64x4;

    int immediate = -1;
    if (definition.arguments.count > 1) {
        constexpr uint32_t byte = 0xff;
        immediate = static_cast<int>(definition.arguments[1]->length & byte);
    }
    const bool is_unary = f.parameters.count == 1;
    const bool is_shift =
        immediate >= 0 && is_unary &&
        (mnemonic.starts_with("psll") || mnemonic.starts_with("psrl") ||
         mnemonic.starts_with("psra"));
    uint32_t code = 0;
    bool found = false;
    if (is_shift)
        found = codegen::x64_operator_by_count(
            name.data(), static_cast<uint32_t>(immediate), &code);
    else
        found = codegen::x64_instruction_named(name.data(), is_unary, immediate,
                                               &code);
    VCHECK(found);

    const Value left = b.load_vector(arguments[0], vector, layout.align);
    Value right = left;
    if (!is_unary)
        right = b.load_vector(arguments[1], vector, layout.align);
    if (mnemonic == "pmovmskb")
        return b.x86(vir::Type::I32, left, right, code);
    if (!into.id)
        into = slot_of(t);
    b.store_vector(into, b.x86(vector, left, right, code), layout.align);
    return into;
}

/* C's memcmp */
Value FunctionLowering::compare_bytes(Value x, Value y, Value size)
{
    Signature signature;
    signature.result(Scalar::I32);
    signature.parameter(Scalar::Ptr);
    signature.parameter(Scalar::Ptr);
    signature.parameter(Scalar::U64);
    if (crate.object.is_windows())
        signature.microsoft();
    const std::array<Value, 3> pieces = {x, y, size};
    return b.call(b.symbol_address(crate.c_function("memcmp")), signature,
                  pieces.data(), 3, Scalar::I32, true);
}

/* core's intrinsics that take a pointer apart, or make one */
Value FunctionLowering::pointer_parts(Type *definition, const Value *arguments,
                                      Value into)
{
    Type *t = definition->arguments[0];
    Type *made = program.signature_of(definition).result;
    if (definition->function->intrinsic == Intrinsic::Metadata) {
        if (!program.unsized_tail(t))
            return {};
        if (!into.id)
            into = slot_of(made);
        store_scalar(Scalar::U64, into, open_fat(arguments[0]).length);
        return load(made, into);
    }
    if (definition->function->intrinsic == Intrinsic::JoinPointer) {
        if (!program.unsized_tail(t->element))
            return arguments[0];
        return make_fat(arguments[0],
                        load_scalar(Scalar::U64, spill(definition->arguments[2],
                                                       arguments[1])),
                        into);
    }
    const Value bytes =
        combine(Binary::Mul, arguments[1],
                size_constant(program.layout_of(t->element).size));
    return b.offset(open_fat(arguments[0]).address, bytes);
}

Value FunctionLowering::intrinsic(Type *definition, const Value *arguments,
                                  Value into)
{
    Type *t = types.unit_type;
    if (!definition->arguments.empty())
        t = definition->arguments[0];
    const Layout &layout = program.layout_of(t);
    const SignatureTypes signature_types = program.signature_of(definition);
    switch (definition->function->intrinsic) {
    case Intrinsic::WrappingAdd:
        return lane_binary(Binary::Add, t, arguments[0], arguments[1]);
    case Intrinsic::WrappingSubtract:
        return lane_binary(Binary::Sub, t, arguments[0], arguments[1]);
    case Intrinsic::WrappingMultiply:
        return lane_binary(Binary::Mul, t, arguments[0], arguments[1]);
    case Intrinsic::AddOverflows:
        return overflowing(Binary::Add, definition, arguments, into);
    case Intrinsic::SubtractOverflows:
        return overflowing(Binary::Sub, definition, arguments, into);
    case Intrinsic::MultiplyOverflows:
        return overflowing(Binary::Mul, definition, arguments, into);
    case Intrinsic::AtomicLoad:
    case Intrinsic::AtomicStore:
    case Intrinsic::AtomicExchange:
    case Intrinsic::AtomicCompareExchange:
    case Intrinsic::AtomicAdd:
    case Intrinsic::AtomicSubtract:
    case Intrinsic::AtomicAnd:
    case Intrinsic::AtomicOr:
    case Intrinsic::AtomicXor:
    case Intrinsic::AtomicNand:
    case Intrinsic::AtomicLesser:
    case Intrinsic::AtomicGreater:
    case Intrinsic::AtomicFence:
        return atomic(definition, arguments, into);
    case Intrinsic::Lanes:
        return lanes_intrinsic(definition, arguments, into);
    case Intrinsic::Instruction:
        return instruction(*definition, arguments, into);
    case Intrinsic::Splat: {
        constexpr uint32_t half = 16;
        if (!into.id)
            into = slot_of(t);
        const Value lanes = b.splat(arguments[0]);
        for (uint32_t at = 0; at < layout.size; at += half)
            b.store_vector(b.offset(into, size_constant(at)), lanes, half);
        return into;
    }
    case Intrinsic::LoadUnaligned:
    case Intrinsic::StoreUnaligned:
        return unaligned(definition->function->intrinsic, t, arguments, into);
    case Intrinsic::LoadVolatile:
    case Intrinsic::StoreVolatile:
    case Intrinsic::LoadVolatileUnaligned:
    case Intrinsic::StoreVolatileUnaligned:
        return volatile_access(definition->function->intrinsic, t, arguments,
                               into);
    case Intrinsic::VariantCount:
        /* (what it is of a type that is no enum is not said) */
        if (!t->is(Type::Kind::Adt) || !t->adt->is_enum)
            return size_constant(0);
        return size_constant(t->adt->variants.count);
    case Intrinsic::Divide:
        return lane_binary(Binary::Div, t, arguments[0], arguments[1]);
    case Intrinsic::Remainder:
        return lane_binary(Binary::Rem, t, arguments[0], arguments[1]);
    case Intrinsic::ShiftLeft:
        return shift(Operator::ShiftLeft, t, arguments[0], arguments[1],
                     signature_types.parameters[1]);
    case Intrinsic::ShiftRight:
        return shift(Operator::ShiftRight, t, arguments[0], arguments[1],
                     signature_types.parameters[1]);
    case Intrinsic::Convert:
        return convert_number(arguments[0], t, definition->arguments[1]);
    case Intrinsic::SwapBytes:
        return swap_bytes(t, arguments[0]);
    case Intrinsic::RotateLeft:
        return rotated("__rotate_left", definition, arguments);
    case Intrinsic::RotateRight:
        return rotated("__rotate_right", definition, arguments);
    case Intrinsic::SaturatingAdd:
        return call_generic("__saturating_add", definition, arguments, into);
    case Intrinsic::SaturatingSubtract:
        return call_generic("__saturating_sub", definition, arguments, into);
    case Intrinsic::ReverseBits:
        return call_generic("__reverse_bits", definition, arguments, into);
    case Intrinsic::Lesser:
        return call_generic("__lesser", definition, arguments, into);
    case Intrinsic::Greater:
        return call_generic("__greater", definition, arguments, into);
    case Intrinsic::CountOnes:
    case Intrinsic::LeadingZeros:
    case Intrinsic::TrailingZeros:
        if (!t->is(Type::Kind::Integer)) {
            static_cast<void>(refuse_intrinsic("expected basic integer type"));
            return anything(signature_types.result, into);
        }
        /* (core's are of the type counted in) */
        return convert_number(
            count_bits(definition->function->intrinsic, t, arguments[0]),
            types.u32, program.signature_of(definition).result);
    case Intrinsic::SquareRoot:
        return square_root(program.signature_of(definition).result,
                           arguments[0]);
    case Intrinsic::OfFloat: {
        std::string_view name{
            unit.text_of(definition->function->name),
            static_cast<size_t>(unit.length_of(definition->function->name))};
        if (name == "powf")
            name = "pow";
        const char *of = "f64";
        if (t == types.f16)
            of = "f16";
        else if (t == types.f32)
            of = "f32";
        else if (t == types.f128)
            of = "f128";
        return call_prelude(
            unit.pool.text(name.data(), name.size(), of, strlen(of), ""),
            arguments, into);
    }
    case Intrinsic::OfQuad:
        return call_prelude(
            quad_function({unit.text_of(definition->function->name),
                           static_cast<size_t>(
                               unit.length_of(definition->function->name))}),
            arguments, into);
    case Intrinsic::FieldOffset:
        return b.integer(vir::Type::I64,
                         static_cast<int64_t>(program.offset_of_field(*t)));
    case Intrinsic::SizeOf:
        return size_constant(layout.size);
    case Intrinsic::AlignOf:
        return size_constant(layout.align);
    case Intrinsic::Length:
        return open_fat(arguments[0]).length;
    case Intrinsic::Data:
        return open_fat(arguments[0]).address;
    case Intrinsic::MakeSlice:
        return make_fat(arguments[0], arguments[1], into);
    case Intrinsic::Reinterpret: {
        Type *to = definition->arguments[1];
        if (program.layout_of(to).size > layout.size)
            return anything(to, into);
        return load(to, spill(t, arguments[0]));
    }
    case Intrinsic::SameBytes: {
        const SignatureTypes signature = program.lowered_signature(definition);
        return load(signature.result,
                    spill(signature.parameters[0], arguments[0]));
    }
    case Intrinsic::Transmute: {
        Type *to = definition->arguments[1];
        if (program.layout_of(to).size != layout.size) {
            unit.error(definition->function->at, "E0512",
                       "cannot transmute between types of different sizes");
            return anything(to, into);
        }
        const Value from = spill(t, arguments[0]);
        check_enum(to, from);
        return load(to, from);
    }
    case Intrinsic::Offset: {
        /* (offset<Ptr, Delta> since 1.71) */
        uint64_t size = layout.size;
        if (definition->arguments.count > 1)
            size = program.layout_of(t->element).size;
        Value bytes = b.binary(Binary::Mul, arguments[1], size_constant(size),
                               false, false);
        return b.offset(arguments[0], bytes);
    }
    case Intrinsic::EqualParts:
        return equal_parts(t, arguments[0], arguments[1]);
    case Intrinsic::CompareParts:
        return order_parts(*program.compare_trait, definition->arguments[1], t,
                           arguments, into);
    case Intrinsic::OrderParts:
        return order_parts(*program.order_trait, definition->arguments[1], t,
                           arguments, into);
    case Intrinsic::CloneParts:
        if (!into.id)
            into = slot_of(t);
        clone_parts(t, arguments[0], into);
        return load(t, into);
    case Intrinsic::FormatParts:
        return format_parts(t, arguments[0], arguments[1], into);
    case Intrinsic::SizeOfValue:
    case Intrinsic::AlignOfValue: {
        Value length;
        if (program.unsized_tail(t))
            length = open_fat(arguments[0]).length;
        const Extent extent = extent_of(t, length);
        if (definition->function->intrinsic == Intrinsic::SizeOfValue)
            return extent.size;
        return extent.align;
    }
    case Intrinsic::TableSize:
        return table_word(Scalar::U64, arguments[0], 1);
    case Intrinsic::TableAlign:
        return table_word(Scalar::U64, arguments[0], 2);
    case Intrinsic::Metadata:
    case Intrinsic::JoinPointer:
    case Intrinsic::ElementPointer:
        return pointer_parts(definition, arguments, into);
    case Intrinsic::Select: {
        Type *chosen = TypeTable::known(definition->arguments[2]);
        if (chosen->is(Type::Kind::Definition)) {
            OwnedArray<Value> fields;
            const List<FieldLayout> &parts = layout.variants[0];
            for (const FieldLayout &part : parts)
                fields.push_back(load(
                    part.type,
                    b.offset(arguments[0], static_cast<int64_t>(part.offset))));
            crate.has_other_in_constant(chosen, definition->arguments[1]);
            return call_function(chosen, fields.data(), into);
        }
        const std::array<Type *, 2> of = {definition->arguments[2], t};
        Type *called = program.implementation_of(types.definition(
            program.call_trait->functions[0], unit.pool.list(of.data(), 2)));
        VCHECK(called);
        const std::array<Value, 2> given = {arguments[2], arguments[0]};
        return call_function(called, given.data(), into);
    }
    case Intrinsic::CompareBytes:
        return compare_bytes(arguments[0], arguments[1], arguments[2]);
    case Intrinsic::BytesEqual:
        return b.compare(Compare::Eq,
                         compare_bytes(arguments[0], arguments[1],
                                       size_constant(layout.size)),
                         b.integer(vir::Type::I32, 0), false);
    case Intrinsic::ThreeWay: {
        /* (Less is -1, Equal 0, Greater 1) */
        Type *ordering = program.signature_of(definition).result;
        if (!into.id)
            into = slot_of(ordering);
        const Value above =
            compare_numbers(Compare::Gt, t, arguments[0], arguments[1]);
        const Value below =
            compare_numbers(Compare::Lt, t, arguments[0], arguments[1]);
        store_scalar(Scalar::I8, into, combine(Binary::Sub, above, below));
        return load(ordering, into);
    }
    case Intrinsic::CatchUnwind:
        return catch_unwind(definition, arguments);
    case Intrinsic::TheAllocator:
        return static_address(*unit.allocator);
    case Intrinsic::StartList:
        if (!into.id)
            into = slot_of(t);
        b.start_list(into);
        return into;
    case Intrinsic::NextArgument: {
        const Scalar s = scalar_of(*t);
        const uint32_t size = codegen::gen::scalar_size(s);
        uint8_t kept_in = vir::VirClassInt;
        if (s == Scalar::F64)
            kept_in = vir::VirClassF64;
        const Value at =
            b.next_argument(arguments[0], {.kind = Passing::Kind::Registers,
                                           .pieces = 1,
                                           .classes = {kept_in},
                                           .size = size,
                                           .align = size});
        return load(t, at);
    }
    case Intrinsic::Assembly:
        VBUG("asm! is lowered from its call");
    case Intrinsic::CallerLocation:
        return location();
    case Intrinsic::ChecksOn:
        return b.integer(vir::Type::I32, static_cast<int64_t>(checks.misuse));
    case Intrinsic::ChecksOverflow:
        return b.integer(vir::Type::I32, static_cast<int64_t>(checks.overflow));
    case Intrinsic::AssertInhabited:
        require_inhabited(t);
        return {};
    case Intrinsic::AssertZeroValid:
        if (require_inhabited(t) && !program.may_be_filled(t, 0))
            panic_about("attempted to zero-initialize type `", t,
                        "`, which is invalid");
        return {};
    case Intrinsic::AssertFilledValid:
        if (require_inhabited(t) && !program.may_be_filled(t, 1))
            panic_about("attempted to leave type `", t,
                        "` uninitialized, which is invalid");
        return {};
    case Intrinsic::DropInPlace:
        drop_at(t, arguments[0]);
        return {};
    case Intrinsic::NeedsDrop:
        return b.integer(vir::Type::I32,
                         static_cast<int64_t>(program.needs_drop(t)));
    case Intrinsic::Absolute:
        return absolute(t, arguments[0]);
    case Intrinsic::TypeNumber: {
        const Value number = b.integer(
            vir::Type::I64, std::bit_cast<int64_t>(type_number(program, t)));
        /* (1.101's is a struct of 128 bits) */
        if (!signature_types.result->is(Type::Kind::Adt))
            return number;
        if (!into.id)
            into = slot_of(signature_types.result);
        store_scalar(Scalar::U64, into, number);
        store_scalar(Scalar::U64, b.offset(into, int64_t{8}), number);
        return load(signature_types.result, into);
    }
    case Intrinsic::TypeName: {
        OwnedArray<char> name;
        types.spell_paths(t, name);
        name.push_back('\0');
        return text(name.data());
    }
    case Intrinsic::StoreInBox: {
        /* (the pointer is its first field: a Unique) */
        const FieldLayout &pointer =
            program.layout_of(signature_types.result).variants[0][0];
        const Value at =
            b.offset(arguments[0], static_cast<int64_t>(pointer.offset));
        store(t, load(types.pointer(t, true), at), arguments[1]);
        return arguments[0];
    }
    case Intrinsic::Distance:
        return b.binary(Binary::Div, b.difference(arguments[0], arguments[1]),
                        size_constant(std::max<uint64_t>(layout.size, 1)), true,
                        false);
    case Intrinsic::PointersEqual:
        return b.compare(Compare::Eq, arguments[0], arguments[1], false);
    case Intrinsic::PointersDiffer:
        return b.compare(Compare::Ne, arguments[0], arguments[1], false);
    case Intrinsic::Move:
    case Intrinsic::MoveTo:
    case Intrinsic::Fill: {
        const char *name = "memmove";
        std::array<Value, 3> pieces = {arguments[1], arguments[0], {}};
        Scalar second = Scalar::Ptr;
        if (definition->function->intrinsic == Intrinsic::MoveTo)
            pieces = {arguments[0], arguments[1], {}};
        if (definition->function->intrinsic == Intrinsic::Fill) {
            name = "memset";
            second = Scalar::I32;
            pieces = {
                arguments[0],
                b.to_piece(b.convert(arguments[1], Scalar::U8, Scalar::I32),
                           Scalar::I32),
                {}};
        }
        if (definition->function->intrinsic == Intrinsic::MoveTo &&
            copy_known(t, arguments))
            return {};
        pieces[2] = b.binary(Binary::Mul, arguments[2],
                             size_constant(layout.size), false, false);
        Signature signature;
        signature.result(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(second);
        signature.parameter(Scalar::U64);
        if (crate.object.is_windows())
            signature.microsoft();
        b.call(b.symbol_address(crate.c_function(name)), signature,
               pieces.data(), 3, Scalar::Ptr, true);
        return {};
    }
    case Intrinsic::Load:
        return load(t, arguments[0]);
    case Intrinsic::Store:
        store(t, arguments[0], arguments[1]);
        return {};
    case Intrinsic::FirstOne: {
        if (t->is_wide())
            return convert_number(
                count_bits(Intrinsic::TrailingZeros, t, arguments[0]),
                types.u32, signature_types.result);
        Scalar s = scalar_of(*t);
        return b.convert(b.bits(vir::Op::Ctz,
                                b.convert(arguments[0], s, Scalar::U64),
                                vir::VirInsnFlagNz),
                         Scalar::U64, scalar_of(*signature_types.result));
    }
    case Intrinsic::Same:
        return arguments[0];
    case Intrinsic::Trap:
        b.trap();
        return {};
    case Intrinsic::Discriminant:
        if (signature_types.result->is_wide())
            return wide_discriminant(t, arguments[0]);
        if (signature_types.result == types.isize)
            return ordered_discriminant(t, arguments[0]);
        return b.convert(discriminant(t, arguments[0]), Scalar::I64,
                         scalar_of(*signature_types.result));
    case Intrinsic::Nothing:
    case Intrinsic::None:
        break;
    }
    return {};
}

/* ---- derives ---- */

/* a & of whole's i-th field, `of` being one of whole: the last may have no
   size, and then `of` has what is known of it */
Value FunctionLowering::borrowed_field(Type *whole, List<FieldLayout> fields,
                                       uint32_t i, Value of)
{
    if (program.unsized_tail(whole))
        return reference_to(field_of(whole, open_fat(of), i), {});
    return aligned_field(whole, fields[i], of);
}

/* the fields of the values at x and y, one after the other, until two
   differ */
Value FunctionLowering::equal_parts(Type *t, Value x, Value y)
{
    Value made = make_slot(1, 1);
    Label differs = b.label(), end = b.label();
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 0));
    if (t->is(Type::Kind::Array)) {
        std::array<Value, 2> slices = {
            make_fat(x, size_constant(t->length), {}),
            make_fat(y, size_constant(t->length), {})};
        Type *slice = types.slice(t->element);
        return call_function(program.method_of(*program.equal_trait, 0, slice),
                             slices.data(), {});
    }
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum) {
        if (!layout.size)
            return b.integer(vir::Type::I32, 1);
        if (!layout.is_single)
            tag = load_tag(t, x);
    }
    if (tag.id) {
        test(b.compare(Compare::Eq, tag, load_tag(t, y), false), differs);
    }
    Label equal = b.label();
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        if ((tag.id && fields.empty()) || !layout.may_be(n))
            continue;
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        for (uint32_t i = 0; i < fields.count; i++) {
            Type *field = fields[i].type;
            const std::array<Value, 2> parts = {
                borrowed_field(t, fields, i, x),
                borrowed_field(t, fields, i, y)};
            if (program.unsized_tail(field))
                test(call_function(
                         program.method_of(*program.equal_trait, 0, field),
                         parts.data(), {}),
                     differs);
            else
                test(
                    equals(field, load(field, parts[0]), load(field, parts[1])),
                    differs);
        }
        b.branch(equal);
        b.place(next);
    }
    b.place(equal);
    store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 1));
    b.branch(end);
    b.place(differs);
    b.place(end);
    return load_scalar(Scalar::Bool, made);
}

/* partial_cmp or cmp, whose result is a `made`: the first field's that is not
   arguments[3], Equal.  arguments[2] is the variants' */
Value FunctionLowering::order_parts(const Trait &trait, Type *made, Type *t,
                                    const Value *arguments, Value into)
{
    const Value x = arguments[0], y = arguments[1];
    if (t->is(Type::Kind::Array)) {
        std::array<Value, 2> slices = {
            make_fat(x, size_constant(t->length), {}),
            make_fat(y, size_constant(t->length), {})};
        return call_function(
            program.method_of(trait, 0, types.slice(t->element)), slices.data(),
            into);
    }
    Value found = slot_of(made);
    store(made, found, arguments[2]);
    const Value equal = arguments[3];
    Label end = b.label();
    test(equals(made, load(made, found), equal), end);
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && !layout.is_single)
        tag = load_tag(t, x);
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        if ((tag.id && fields.empty()) || !layout.may_be(n))
            continue;
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        for (uint32_t i = 0; i < fields.count; i++) {
            const std::array<Value, 2> parts = {
                borrowed_field(t, fields, i, x),
                borrowed_field(t, fields, i, y)};
            store(made, found,
                  call_function(program.method_of(trait, 0, fields[i].type),
                                parts.data(), {}));
            test(equals(made, load(made, found), equal), end);
        }
        b.branch(end);
        b.place(next);
    }
    b.branch(end);
    b.place(end);
    return load(made, found);
}

/* the value at from cloned to into, field by field */
void FunctionLowering::clone_parts(Type *t, Value from, Value into)
{
    store(t, into, load(t, from));
    if (program.is_copy(t))
        return;
    Function *clone = program.clone_trait->functions[0];
    if (t->is(Type::Kind::Array)) {
        uint64_t stride = program.layout_of(t->element).size;
        for (uint64_t i = 0; i < t->length; i++) {
            auto offset = static_cast<int64_t>(i * stride);
            Value x = b.offset(from, offset), to = b.offset(into, offset);
            store(t->element, to,
                  call_function(types.definition(
                                    clone, {.items = &t->element, .count = 1}),
                                &x, to));
        }
        return;
    }
    const Layout &layout = program.layout_of(t);
    Value tag;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && !layout.is_single)
        tag = load_tag(t, from);
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag,
                           b.integer(tag.type, t->adt->variants[n].value),
                           false),
                 next);
        const size_t rest = scheduled.size();
        const List<FieldLayout> &fields = layout.variants[n];
        for (uint32_t i = 0; i < fields.count; i++) {
            const FieldLayout &field = fields[i];
            if (program.is_copy(field.type) || !layout.may_be(n))
                continue;
            auto offset = static_cast<int64_t>(field.offset);
            Value x = b.offset(from, offset), to = b.offset(into, offset);
            Type *of = field.type;
            store(of, to,
                  call_function(
                      types.definition(clone, {.items = &of, .count = 1}), &x,
                      to));
            /* (the next one's may panic) */
            if (program.needs_drop(of))
                leave({.kind = Rest::Kind::Part,
                       .type = t,
                       .address = into,
                       .part = of,
                       .variant = n,
                       .index = i});
        }
        scheduled.resize(rest);
        b.place(next);
    }
}

/* f.debug_struct(name)...finish(): what derive(Debug) writes of x, a t */
Value FunctionLowering::format_parts(Type *t, Value x, Value formatter,
                                     Value into)
{
    Label end = b.label();
    const Layout &layout = program.layout_of(t);
    Type *object = types.object(program.debug_trait, {});
    if (!into.id)
        into = slot_of(program
                           .signature_of(types.definition(
                               program.prelude_function("__debug_parts"), {}))
                           .result);
    Value tag;
    if (t->adt->is_enum && !layout.is_single)
        tag = load_tag(t, x);
    constexpr uint32_t word = 8, reference = 2 * word;
    for (uint32_t n = 0; n < layout.variants.count; n++) {
        const List<FieldLayout> &fields = layout.variants[n];
        const Variant &v = t->adt->variants[n];
        if (!layout.may_be(n))
            continue;
        OwnedArray<uint8_t> name;
        uint32_t written = fields.count;
        if (unit.debug_format != DebugFormat::Full)
            written = 0;
        if (unit.debug_format != DebugFormat::None)
            append_name(v.name, name);
        Label next = b.label();
        if (tag.id)
            test(b.compare(Compare::Eq, tag, b.integer(tag.type, v.value),
                           false),
                 next);
        const bool is_named = v.shape == Variant::Shape::Named;
        const uint32_t size = std::max(written, 1u) * reference;
        const Value names = make_slot(size, word),
                    values = make_slot(size, word);
        for (uint32_t i = 0; i < written; i++) {
            Type *of = fields[i].type;
            Value from = borrowed_field(t, fields, i, x);
            /* (what has no size is behind a & of its own) */
            if (program.unsized_tail(of)) {
                const Value held = make_slot(reference, word);
                of = types.reference(of, false);
                store(of, held, from);
                from = held;
            }
            unsize(from, of, object, b.offset(values, int64_t{i} * reference));
            if (!is_named)
                continue;
            OwnedArray<uint8_t> field;
            append_name(v.fields[i].name, field);
            make_fat(b.symbol_address(crate.object.string(
                         {.items = field.data(), .count = field.size()})),
                     size_constant(field.size()),
                     b.offset(names, int64_t{i} * reference));
        }
        uint32_t named = 0;
        if (is_named)
            named = written;
        const std::array<Value, 4> arguments = {
            formatter, text({.items = name.data(), .count = name.size()}),
            make_fat(names, size_constant(named), {}),
            make_fat(values, size_constant(written), {})};
        call_prelude("__debug_parts", arguments.data(), into);
        b.branch(end);
        b.place(next);
    }
    /* (an enum without variants) */
    if (!b.is_terminated())
        b.branch(end);
    b.place(end);
    return into;
}

void FunctionLowering::append_name(Name name, OwnedArray<uint8_t> &out) const
{
    for (int i = 0; i < unit.length_of(name); i++)
        out.push_back(static_cast<uint8_t>(unit.text_of(name)[i]));
}

} // namespace rust

} // extern "C++"
