/*
 * lower-expressions.cpp: values and places (lower.h).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* e is written in ( ): not what is_parenthesized only because a macro made it or
   was given it */
static bool has_opened(const Expression &e)
{
    return e.is_parenthesized && e.opened.at;
}

/* where a panic of e's own is: an operator's is at its left operand, a call's
   at what is called; but at the operator, if a macro wrote that around an operand
   it was given.  What is in parentheses begins with them, but for a method, whose
   name it is */
static Location place_of(const Expression &e)
{
    using Kind = Expression::Kind;
    if (has_opened(e) && e.kind != Kind::MethodCall)
        return e.opened;
    const bool is_operator =
        e.kind == Kind::Binary || e.kind == Kind::CompoundAssign;
    if (!is_operator && e.kind != Kind::Call && e.kind != Kind::Index)
        return e.at;
    const Expression *from = e.left;
    while (from && from->left && !has_opened(*from) &&
           (from->kind == Kind::Binary || from->kind == Kind::MethodCall ||
            from->kind == Kind::Field || from->kind == Kind::Try ||
            from->kind == Kind::Cast || from->kind == Kind::Call ||
            from->kind == Kind::Index))
        from = from->left;
    if (!from)
        return e.at;
    Location first = from->at;
    if (has_opened(*from))
        first = from->opened;
    else if (!is_operator)
        return e.at;
    if (e.at.expansion && e.at.expansion != first.expansion)
        return e.at;
    return first;
}

using codegen::gen::scalar_is_signed;

/* ---- places ---- */

Reached FunctionLowering::reach_through(Expression *e, uint32_t peeled,
                                        Type *&t)
{
    t = used_type(e);
    if (!peeled) {
        Reached at = reach(e);
        if (t->is(Type::Kind::Array))
            at.length = size_constant(t->length);
        return at;
    }
    Value v;
    uint32_t read = peeled;
    /* (a closure may have the place itself) */
    while (read > 1 && !(v = held_reference(*e, read)).id)
        read--;
    if (read == 1)
        v = evaluate(e);
    for (uint32_t i = 1; i < peeled; i++) {
        t = t->element;
        if (i >= read)
            v = load(t, v);
    }
    t = t->element;
    if (program.unsized_tail(t))
        return open_fat(v);
    Reached at{.address = v};
    if (t->is(Type::Kind::Array))
        at.length = size_constant(t->length);
    return at;
}

/* a[i], a[i..j]: where it is, after the check that it is in a */
Reached FunctionLowering::reach_index(Expression *e)
{
    Type *t = nullptr;
    Reached whole = reach_through(e->left, e->peeled, t);
    if (e->callee) {
        std::array<Value, 2> arguments = {reference_to(whole, {}), {}};
        if (!program.unsized_tail(t) && !t->is(Type::Kind::Array))
            arguments[0] = whole.address;
        arguments[1] = evaluate(e->right);
        /* (its caller's place, as rustc has it) */
        const Location outer = current;
        current = e->name_at;
        Value found = call_function(e->callee, arguments.data(), {});
        current = outer;
        if (program.unsized_tail(e->type))
            return open_fat(found);
        return {.address = found};
    }
    uint64_t stride = program.layout_of(t->element).size;
    if (e->right->kind != Expression::Kind::Range) {
        Value index = evaluate(e->right);
        Label good = b.label(), bad = b.label();
        b.branch_if(b.compare(Compare::Lt, index, whole.length, false), good,
                    bad);
        b.place(bad);
        std::array<Value, 3> arguments = {index, whole.length, location()};
        call_prelude("__index_out_of_bounds", arguments.data());
        b.place(good);
        Value bytes =
            b.binary(Binary::Mul, index, size_constant(stride), false, false);
        return {.address = b.offset(whole.address, bytes)};
    }
    const Expression &range = *e->right;
    Value from = size_constant(0), to = whole.length;
    if (range.left)
        from = evaluate(range.left);
    if (range.right)
        to = evaluate(range.right);
    if (range.is_inclusive) {
        /* (usize::MAX + 1 would wrap to a range that is there) */
        Label fits = b.label(), wraps = b.label();
        b.branch_if(
            b.compare(Compare::Ne, to, size_constant(UINT64_MAX), false), fits,
            wraps);
        b.place(wraps);
        std::array<Value, 4> past = {from, to, whole.length, location()};
        call_prelude("__range_out_of_bounds", past.data());
        b.place(fits);
        to = b.binary(Binary::Add, to, size_constant(1), false, false);
    }
    Label ordered = b.label(), good = b.label(), bad = b.label();
    b.branch_if(b.compare(Compare::Le, from, to, false), ordered, bad);
    b.place(ordered);
    b.branch_if(b.compare(Compare::Le, to, whole.length, false), good, bad);
    b.place(bad);
    std::array<Value, 4> arguments = {from, to, whole.length, location()};
    call_prelude("__range_out_of_bounds", arguments.data());
    b.place(good);
    Value bytes =
        b.binary(Binary::Mul, from, size_constant(stride), false, false);
    return {.address = b.offset(whole.address, bytes),
            .length = b.binary(Binary::Sub, to, from, false, false)};
}

/* where e, a place before any adjustment, is; no address: it is none */
/* the Box that e dereferences, without a call; null: it is a reference */
Type *FunctionLowering::box_behind(const Expression &e)
{
    Type *t = used_type(e.left);
    for (uint32_t i = 0; i < e.peeled; i++)
        t = t->element;
    if (e.callee || !program.is_box(*t))
        return nullptr;
    return t;
}

/* the pointer of the Box at address */
Value FunctionLowering::box_pointer(Type *box, Value address)
{
    if (b.is_terminated())
        return address;
    return load(types.pointer(box->arguments[0], true),
                b.offset(address, offset_in(box, 0, 0)));
}

/* box value */
Value FunctionLowering::evaluate_box(Expression *e, Value into)
{
    Type *content = used_type(e->left), *t = e->type;
    const Value v = evaluate(e->left);
    if (b.is_terminated())
        return anything(t, into);
    const Layout &layout = program.layout_of(content);
    const std::array<Value, 2> arguments = {size_constant(layout.size),
                                            size_constant(layout.align)};
    const Value to = call_function(types.definition(program.box_allocate, {}),
                                   arguments.data(), {});
    store(content, to, v);
    if (!into.id)
        into = slot_of(t);
    store_scalar(Scalar::Ptr, b.offset(into, offset_in(t, 0, 0)), to);
    return into;
}

Value FunctionLowering::static_address(Constant &c)
{
    const Symbol s = crate.static_symbol(c);
    if (c.placement.is_thread)
        return b.thread_address(s, crate.object.thread_model(!c.is_external));
    return b.symbol_address(s);
}

Reached FunctionLowering::reach_place(Expression *e)
{
    if (const Local *held = held_place(*e, 0))
        return held_at(*held);
    switch (e->kind) {
    case Expression::Kind::Path:
        if (e->local) {
            VCHECK(e->local->is_late || e->local->slot_of == self);
            return {.address = local_slot(e->local),
                    .length = e->local->length};
        }
        if (e->constant && e->constant->is_static)
            return {.address = static_address(*e->constant)};
        return {};
    case Expression::Kind::Dereference: {
        Value v;
        if (e->callee) {
            Type *t = nullptr;
            const Reached at = reach_through(e->left, e->peeled, t);
            v = at.address;
            if (program.unsized_tail(t))
                v = reference_to(at, {});
            v = call_function(e->callee, &v, {});
        } else if (Type *box = box_behind(*e)) {
            v = box_pointer(box,
                            reach_through(e->left, e->peeled, box).address);
        } else {
            v = evaluate(e->left);
            if (used_type(e->left)->is(Type::Kind::Pointer))
                check_pointer(e->type, v);
        }
        if (program.unsized_tail(e->type))
            return open_fat(v);
        return {.address = v};
    }
    case Expression::Kind::Field: {
        Type *t = nullptr;
        Reached whole = reach_through(e->left, e->peeled, t);
        return field_of(t, whole, e->field);
    }
    case Expression::Kind::Index:
        return reach_index(e);
    default:
        return {};
    }
}

/* address, a raw pointer that a t is read, written or borrowed through, leads
   to one: it is not null, and aligned */
void FunctionLowering::check_pointer(Type *t, Value address)
{
    if (reason == Reason::Name || !may_misuse(instance) ||
        program.unsized_tail(t) || b.is_terminated())
        return;
    const Layout &layout = program.layout_of(t);
    const Value number = b.convert(address, Scalar::Ptr, Scalar::U64);
    /* (`&(*p).a` is a reference to an A) */
    uint32_t least = layout.align;
    if (reason == Reason::Borrow && !program.unsized_tail(borrowed))
        least = std::min(least, program.layout_of(borrowed).align);
    if (least > 1) {
        const Value align = size_constant(least);
        const Value over = b.binary(Binary::And, number,
                                    size_constant(least - 1), false, false);
        const std::array<Value, 2> arguments = {align, number};
        panic_unless(b.compare(Compare::Eq, over, size_constant(0), false),
                     "panic_misaligned_pointer_dereference", arguments.data());
    }
    if (layout.size || reason == Reason::Borrow)
        panic_unless(b.compare(Compare::Ne, number, size_constant(0), false),
                     "panic_null_pointer_dereference", nullptr);
}

/* what is at address was transmuted to t: if that is an enum, it has the tag of
   one of its variants */
void FunctionLowering::check_enum(Type *t, Value address)
{
    if (!t->is(Type::Kind::Adt) || !t->adt->is_enum || t->adt->has_wide_tag ||
        !may_misuse(instance) || b.is_terminated())
        return;
    const Layout &layout = program.layout_of(t);
    const List<Variant> &variants = t->adt->variants;
    Value found = b.integer(vir::Type::I32, 0), tag = size_constant(0);
    Value is_known = b.integer(vir::Type::I32, 0);
    if (layout.is_single && !t->adt->representation.number) {
        if (!program.is_uninhabited(t, 0))
            return;
    } else if (!layout.is_tagless) {
        found = load_scalar(layout.own_tag, address);
        const Niche stored{.scalar = layout.own_tag};
        tag =
            b.binary(Binary::And, b.convert(found, layout.own_tag, Scalar::U64),
                     size_constant(stored.mask()), false, false);
        for (const Variant &v : variants)
            is_known =
                b.binary(Binary::Or, is_known,
                         b.compare(Compare::Eq, found,
                                   b.integer(found.type, v.value), false),
                         false, false);
    } else {
        if (layout.tag.is_wide)
            return;
        /* (the values that no variant has are those behind the last one) */
        const Scalar scalar = layout.tag.scalar;
        found = load_scalar(
            scalar, b.offset(address, static_cast<int64_t>(layout.tag.offset)));
        tag = b.convert(found, scalar, Scalar::U64);
        const uint64_t mask = layout.tag.mask();
        const Value past = b.binary(
            Binary::And,
            b.binary(Binary::Sub, tag,
                     size_constant((layout.tag.last + 1) & mask), false, false),
            size_constant(mask), false, false);
        const uint64_t used = (layout.first_value - layout.tag.last - 1) & mask;
        is_known = b.compare(Compare::Ge, past,
                             size_constant(layout.tag.count()), false);
        const Value number = b.binary(
            Binary::And,
            b.binary(Binary::Sub, past, size_constant(used), false, false),
            size_constant(mask), false, false);
        is_known = b.binary(Binary::Or, is_known,
                            b.compare(Compare::Lt, number,
                                      size_constant(layout.empty_count), false),
                            false, false);
    }
    const std::array<Value, 1> arguments = {
        wide_convert(tag, types.named(unit.intern("u64")),
                     types.named(unit.intern("u128")))};
    panic_unless(is_known, "panic_invalid_enum_construction", arguments.data());
}

/* where e is: a place's own memory, or new memory with e's value */
Reached FunctionLowering::reach(Expression *e)
{
    if (e == shared_base)
        return {.address = b.symbol_address(shared_data)};
    if (e->adjustment == Adjustment::None) {
        const Location outer = current;
        current = place_of(*e);
        const Reached at = reach_place(e);
        current = outer;
        if (at.address.id)
            return at;
    }
    Type *t = used_type(e);
    const bool is_extended = e->is_extended;
    Reached at{.address = spill(t, evaluate(e))};
    if (!b.is_terminated())
        at.owned = own(t, at.address);
    if (at.owned) {
        scheduled[scheduled.size() - 1].is_extended = is_extended;
        at.owned->temporary = e;
        at.owned->at = e->at;
    }
    return at;
}

/* the data of e's value, which lives as long as the program: e is a constant
   or could be one; 0: it is neither */
Symbol FunctionLowering::shared_symbol(Expression *e)
{
    if (CrateLowering::is_place(*e) || e->adjustment != Adjustment::None ||
        !crate.is_shareable(*e))
        return 0;
    const Symbol constant = crate.symbol_named(*e);
    if (constant)
        return constant;
    return crate.promoted(*e, used_type(e));
}

/* where e is, for a shared reference: of a part of a constant that is in the
   constant, not in a copy that ends with the function */
Reached FunctionLowering::reach_shared(Expression *e, uint32_t peeled, Type *&t)
{
    Expression *base = e;
    while (base->adjustment == Adjustment::None &&
           (base->kind == Expression::Kind::Field ||
            base->kind == Expression::Kind::Index ||
            (base->kind == Expression::Kind::Dereference && base->callee)))
        base = base->left;
    const Expression *outer = shared_base;
    const Symbol outer_data = shared_data;
    shared_data = shared_symbol(base);
    shared_base = nullptr;
    if (shared_data)
        shared_base = base;
    Reached at = reach_through(e, peeled, t);
    shared_base = outer;
    shared_data = outer_data;
    return at;
}

/* &e, or &mut e */
Value FunctionLowering::borrow(Expression *e, bool is_mutable, Value into)
{
    require_aligned(*e);
    const Reason outer = reason;
    reason = Reason::Borrow;
    borrowed = used_type(e);
    const Value made = borrow_raw(e, is_mutable, into);
    reason = outer;
    return made;
}

/* &raw const e: it may be anywhere */
Value FunctionLowering::borrow_raw(Expression *e, bool is_mutable, Value into)
{
    Type *t = nullptr;
    Reached at;
    if (is_mutable)
        at = reach_through(e, 0, t);
    else
        at = reach_shared(e, 0, t);
    /* (an array's length is in its type) */
    if (!program.unsized_tail(t))
        at.length = {};
    return reference_to(at, into);
}

/* ---- numbers and paths ---- */

/* a literal, or the language's own number a path names */
Value FunctionLowering::evaluate_number(const Expression *e)
{
    if (!e->type->is(Type::Kind::Float))
        return number(e->type, integer_wrapped(e->value, *e->type));
    if (e->type->is_quad())
        return number(e->type, quad_of(*e));
    double value = e->floating;
    if (e->type->bits == 32)
        value = double{e->single};
    if (e->kind == Expression::Kind::Integer)
        value = static_cast<double>(e->value); /* 1f64 */
    if (e->type->is_half())
        return number(e->type, half_of(value));
    return b.floating(codegen::gen::scalar_type(scalar_of(*e->type)), value);
}

Value FunctionLowering::evaluate_constant(Constant &c, Type *t, Value into)
{
    Bits bits = 0;
    switch (program.evaluate_constant(c, bits)) {
    case Evaluation::Done:
        return number(t, bits);
    case Evaluation::Overflow:
        /* (reported with the constant) */
        return anything(t, into);
    case Evaluation::NotConstant:
        break;
    }
    return constant_at(crate.constant_symbol(c), t, into);
}

/* a copy of the constant's t */
Value FunctionLowering::constant_at(Symbol constant, Type *t, Value into)
{
    cc::RawData data{};
    if (form_of(t) == Form::Nothing || !constant)
        return anything(t, into);
    if (is_integer(*t) && !t->is_wide() && crate.object.data(constant, data))
        return number(t, crate.number_in(constant));
    Value v = load(t, b.symbol_address(constant));
    if (form_of(t) != Form::Memory)
        return v;
    if (!into.id)
        into = slot_of(t);
    store(t, into, v);
    return into;
}

/* T::N: its bits, or what the function of its value returns */
Value FunctionLowering::evaluate_associated(Expression *e, Value into)
{
    Type *t = e->type;
    Type *own = program.implementation_of(e->callee);
    if (!own) {
        if (!unit.errors)
            unit.error(e->at, "E0223", "ambiguous associated constant");
        return anything(t, into);
    }
    if (own->arguments.empty())
        return evaluate_constant(*own->function->constant, t, into);
    Bits bits = 0;
    switch (program.evaluate_associated(own, bits)) {
    case Evaluation::Done:
        return number(t, bits);
    case Evaluation::Overflow:
        unit.error(program.failure_place(own->function->body->at), "E0080",
                   "evaluation of constant value failed");
        return anything(t, into);
    case Evaluation::NotConstant:
        break;
    }
    return constant_at(crate.associated_symbol(own, t), t, into);
}

Value FunctionLowering::evaluate_path(Expression *e, Value into)
{
    Type *t = e->type;
    if (e->is_known)
        return evaluate_number(e);
    if (e->known)
        return constant_at(e->known->value_symbol, t, into);
    if (e->constant && e->callee)
        return evaluate_associated(e, into);
    if (e->variant) {
        if (form_of(t) == Form::Scalar)
            return b.integer(codegen::gen::scalar_type(t->adt->tag),
                             e->variant->value);
        if (form_of(t) == Form::Nothing)
            return {};
        if (!into.id)
            into = slot_of(t);
        set_tag(t, *e->variant, into);
        return into;
    }
    if (e->constant && !e->constant->is_static)
        return evaluate_constant(*e->constant, t, into);
    /* (there is no value to name: a parameter of a function never called) */
    if (t->is(Type::Kind::Never))
        b.trap();
    if (form_of(t) == Form::Nothing && !program.needs_drop(t))
        return {};
    return moved(e, into);
}

/* the value where e is has another owner now */
void FunctionLowering::move_out(const Expression *e)
{
    Owned *place = owned_place(e);
    if (b.is_terminated())
        return;
    if (place && !place->is_moved && is_temporary(*place)) {
        /* (a temporary or a part of one, which was made just now) */
        plan_move(place, e->at);
        set_flags(*place, true);
    }
    moved_from(place);
}

/* the value of a place, copied, or moved out of it */
Value FunctionLowering::moved(Expression *e, Value into)
{
    Type *t = e->type;
    if (t->is(Type::Kind::Reference))
        if (const Value held = held_reference(*e, 1); held.id)
            return held;
    const Reason outer = reason;
    reason = Reason::Use;
    const Reached at = reach_place(e);
    reason = outer;
    Value v;
    /* (*self of a Box<F: ?Sized>, for FnOnce: where it is) */
    if (program.unsized_tail(t))
        v = reference_to(at, {});
    else
        v = load(t, at.address);
    if (program.needs_drop(t) && !can_move(*e))
        refuse_move(e->at);
    if (program.needs_drop(t))
        move_out(e);
    if (form_of(t) == Form::Memory && e != passed) {
        if (!into.id)
            into = slot_of(t);
        store(t, into, v);
        v = into;
    }
    /* (as rustc has it, one that was borrowed keeps its room) */
    if (resumption.frame.id && e->kind == Expression::Kind::Path && e->local &&
        e->moves_away && !e->local->is_lent)
        b.end_slot(at.address);
    return v;
}

/* ---- values with parts ---- */

void FunctionLowering::set_tag(Type *t, const Variant &v, Value address)
{
    if (!t->adt->is_enum)
        return;
    const Layout &layout = program.layout_of(t);
    if (layout.is_single)
        return;
    if (layout.is_tagless) {
        if (v.index == layout.largest)
            return;
        const auto at = static_cast<int64_t>(layout.tag.offset);
        const Value value =
            b.integer(codegen::gen::scalar_type(layout.tag.scalar),
                      static_cast<int64_t>(layout.value_of(v.index)));
        store_scalar(layout.tag.scalar, b.offset(address, at), value);
        if (layout.tag.is_wide)
            store_scalar(layout.tag.scalar, b.offset(address, at + 8), value);
        return;
    }
    if (t->adt->has_wide_tag) {
        store_scalar(Scalar::U64, address,
                     size_constant(static_cast<uint64_t>(v.bits)));
        store_scalar(Scalar::U64, b.offset(address, int64_t{8}),
                     size_constant(static_cast<uint64_t>(v.bits >> 64)));
        return;
    }
    const Scalar tag = layout.own_tag;
    store_scalar(tag, address,
                 b.integer(codegen::gen::scalar_type(tag), v.value));
}

/* a tuple, an array, or a variant's fields in their order */
Value FunctionLowering::evaluate_parts(Expression *e, Value into)
{
    Type *t = e->type;
    if (!into.id)
        into = slot_of(t);
    uint32_t variant = 0;
    if (e->variant) {
        variant = e->variant->index;
        set_tag(t, *e->variant, into);
    }
    const size_t first = scheduled.size();
    const bool is_packed = program.layout_of(t).packed != 0;
    for (uint32_t i = 0; i < e->items.count; i++) {
        Value at = b.offset(into, offset_in(t, variant, i));
        Value made_at = at;
        if (is_packed)
            made_at = {};
        store(used_type(e->items[i]), at, evaluate(e->items[i], made_at));
        hold(*e, used_type(e->items[i]), at);
    }
    consume(first);
    return load(t, into);
}

Value FunctionLowering::evaluate_struct(Expression *e, Value into)
{
    Type *t = e->type;
    const Variant &v = *e->variant;
    if (!into.id)
        into = slot_of(t);
    set_tag(t, v, into);
    const List<FieldLayout> &fields = program.layout_of(t).variants[v.index];
    const size_t first = scheduled.size();
    const bool is_packed = program.layout_of(t).packed != 0;
    for (const FieldValue &f : e->fields)
        for (uint32_t i = 0; i < v.fields.count; i++) {
            if (v.fields[i].name != f.name)
                continue;
            Value at = b.offset(into, static_cast<int64_t>(fields[i].offset));
            /* (what makes a value in a place takes it to be aligned) */
            Value made_at = at;
            if (is_packed)
                made_at = {};
            store(used_type(f.value), at, evaluate(f.value, made_at));
            hold(*e, used_type(f.value), at);
        }
    if (!e->left) {
        consume(first);
        return load(t, into);
    }
    /* the base is evaluated last, for the fields that are not given */
    bool is_held_apart = false;
    for (uint32_t i = 0; i < v.fields.count; i++) {
        Local *held = nullptr;
        if (!is_given(*e, i))
            held = held_field(*e->left, i);
        if (!held)
            continue;
        is_held_apart = true;
        store(fields[i].type,
              b.offset(into, static_cast<int64_t>(fields[i].offset)),
              load(fields[i].type, held_at(*held).address));
        if (program.needs_drop(fields[i].type))
            moved_from(owned_local(held, false));
    }
    if (is_held_apart) {
        consume(first);
        return load(t, into);
    }
    Reached base = reach(e->left);
    if (b.is_terminated())
        return anything(t, into);
    Owned *temporary = base.owned;
    if (!base.owned)
        base.owned = owned_place(e->left);
    for (uint32_t i = 0; i < v.fields.count; i++) {
        if (is_given(*e, i))
            continue;
        auto offset = static_cast<int64_t>(fields[i].offset);
        store(fields[i].type, b.offset(into, offset),
              load(fields[i].type, b.offset(base.address, offset)));
        if (!program.needs_drop(fields[i].type))
            continue;
        if (!can_move(*e->left))
            refuse_move(e->left->at);
        const Owned *part = nullptr;
        if (base.owned)
            part = make_part(*base.owned, Owned::Kind::Field, 0, i);
        if (temporary) {
            /* (it is never there again) */
            plan_move(&*temporary->first, e->left->at);
            set_flags(*temporary->first, false);
        } else {
            moved_from(part);
        }
    }
    consume(first);
    return load(t, into);
}

/* `A`, `const { a }` or one of them coerced by `as`: [e; 0] makes none */
static bool is_constant_item(const Expression *e)
{
    while (e->kind == Expression::Kind::Cast)
        e = e->left;
    return e->constant || e->kind == Expression::Kind::Constant;
}

/* [v; n] */
Value FunctionLowering::evaluate_repeat(Expression *e, Value into)
{
    Type *t = e->type, *element = t->element;
    uint64_t size = program.layout_of(t).size;
    Value v = evaluate(e->left);
    if (!t->length && program.needs_drop(element) && !b.is_terminated() &&
        !is_constant_item(e->left))
        drop_at(element, spill(element, v));
    if (!size)
        return {};
    if (!into.id)
        into = slot_of(t);
    Bits bits = 0;
    if (form_of(element) == Form::Scalar &&
        program.evaluate(*e->left, element, {}, bits) == Evaluation::Done &&
        !bits) {
        b.fill(into, program.layout_of(t).align, 0, size);
        return into;
    }
    /* for at in 0..size, by the element's size */
    Value at = make_slot(8, 8);
    store_scalar(Scalar::U64, at, size_constant(0));
    Label again = b.label(), end = b.label();
    b.place(again);
    Value offset = load_scalar(Scalar::U64, at);
    store(element, b.offset(into, offset), v);
    offset =
        b.binary(Binary::Add, offset,
                 size_constant(program.layout_of(element).size), false, false);
    store_scalar(Scalar::U64, at, offset);
    b.branch_if(b.compare(Compare::Lt, offset, size_constant(size), false),
                again, end);
    b.place(end);
    return into;
}

/* Range { start, end }, RangeInclusive { start, end, exhausted: false }; the
   Copy ones have no `exhausted` */
Value FunctionLowering::evaluate_range(Expression *e, Value into)
{
    if (form_of(e->type) == Form::Nothing)
        return {};
    if (!into.id)
        into = slot_of(e->type);
    const List<FieldLayout> &fields = program.layout_of(e->type).variants[0];
    uint32_t i = 0;
    for (Expression *end : {e->left, e->right}) {
        if (!end)
            continue;
        store(used_type(end),
              b.offset(into, static_cast<int64_t>(fields[i].offset)),
              evaluate(end));
        i++;
    }
    if (i < fields.count)
        store_scalar(Scalar::Bool,
                     b.offset(into, static_cast<int64_t>(fields[i].offset)),
                     b.integer(vir::Type::I32, 0));
    return into;
}

/* ---- operators ---- */

Value FunctionLowering::evaluate_assign(Expression *e)
{
    Type *t = used_type(e->right);
    /* _ = value */
    if (e->field) {
        reach(e->right);
        return {};
    }
    /* (not made in its place, which it may read) */
    const size_t first = scheduled.size();
    Value v = evaluate(e->right);
    if (b.is_terminated())
        return {};
    hold(*e, t, v);
    reason = Reason::Use;
    const Value address = reach(e->left).address;
    reason = Reason::Name;
    consume(first);
    if (!program.needs_drop(t)) {
        store(t, address, v);
        return {};
    }
    Owned *place = owned_place(e->left);
    const size_t rest = leave({.kind = Rest::Kind::Assigned,
                               .type = t,
                               .address = address,
                               .place = place,
                               .from = spill(t, v)});
    /* (rustc does not wait for this one) */
    const bool awaited = std::exchange(awaits_drops, false);
    if (place) {
        drop_owned(*place);
    } else {
        refuse_drop(t, e->left->at);
        drop_at(t, aligned(t, address, packed_around(*e->left)));
    }
    awaits_drops = awaited;
    scheduled.resize(rest);
    store(t, address, v);
    if (place)
        set_flags(*place, true);
    return {};
}

Value FunctionLowering::evaluate_compound(Expression *e)
{
    if (e->callee) {
        std::array<Value, 2> arguments;
        arguments[0] = borrow(e->left, true, {});
        arguments[1] = evaluate(e->right);
        return call_function(e->callee, arguments.data(), {});
    }
    /* reference.expressions.compound-assignment: of primitive types the
       right operand is evaluated first */
    Value right = evaluate(e->right);
    Type *t = e->left->type;
    reason = Reason::Use;
    Value address = reach(e->left).address;
    reason = Reason::Name;
    Value left = load(t, address);
    store(t, address, arithmetic(e->op, t, left, right, used_type(e->right)));
    return {};
}

Value FunctionLowering::evaluate_binary(Expression *e, Value into)
{
    Type *t = used_type(e->left);
    if (e->callee && operator_compares(e->op)) {
        std::array<Value, 2> arguments;
        arguments[0] = borrow(e->left, false, {});
        arguments[1] = borrow(e->right, false, {});
        return call_function(e->callee, arguments.data(), into);
    }
    if (e->callee) {
        std::array<Value, 2> arguments;
        const size_t first = scheduled.size();
        arguments[0] = evaluate(e->left);
        hold(*e, t, arguments[0]);
        arguments[1] = evaluate(e->right);
        consume(first);
        return call_function(e->callee, arguments.data(), into);
    }
    if (!operator_compares(e->op)) {
        Value left = evaluate(e->left);
        Value right = evaluate(e->right);
        if (b.is_terminated())
            return anything(e->type, into);
        return arithmetic(e->op, t, left, right, used_type(e->right));
    }
    /* (what == is given it borrows) */
    Value left, right;
    /* (what has no size may have a destructor all the same) */
    if (program.unsized_tail(t) ||
        (form_of(t) != Form::Memory && program.needs_drop(t))) {
        t = types.reference(t, false);
        left = borrow(e->left, false, {});
        right = borrow(e->right, false, {});
    } else if (form_of(t) == Form::Memory && !t->is(Type::Kind::Reference) &&
               !t->is_wide() && !t->is_quad()) {
        require_aligned(*e->left);
        require_aligned(*e->right);
        left = reach(e->left).address;
        right = reach(e->right).address;
    } else {
        left = evaluate(e->left);
        right = evaluate(e->right);
    }
    if (b.is_terminated())
        return anything(e->type, into);
    if (e->op == Operator::Equal || e->op == Operator::NotEqual)
        return equals(t, left, right, e->op == Operator::NotEqual);
    return compares(e->op, t, left, right);
}

Value FunctionLowering::evaluate_unary(Expression *e, Value into)
{
    Type *t = used_type(e->left);
    /* !return 1 */
    if (t->is(Type::Kind::Never))
        return evaluate(e->left);
    if (e->callee) {
        Value argument = evaluate(e->left);
        return call_function(e->callee, &argument, into);
    }
    if (e->kind == Expression::Kind::Not) {
        /* (all its bits, as its type keeps them) */
        Bits flipped = 1;
        if (!t->is(Type::Kind::Bool))
            flipped = integer_wrapped(~Bits{0}, *t);
        return integer_arithmetic(Binary::Xor, t, evaluate(e->left),
                                  number(t, flipped), nullptr);
    }
    /* -128i8 is a number, not a subtraction */
    if (e->left->kind == Expression::Kind::Integer &&
        t->is(Type::Kind::Integer))
        return number(t, Bits{0} - e->left->value);
    Value v = evaluate(e->left);
    if (t->is(Type::Kind::Float))
        return negate_float(t, v);
    if (checks_overflow)
        panic_if(
            compare_numbers(Compare::Eq, t, v, number(t, integer_least(*t))),
            "attempt to negate with overflow");
    return integer_arithmetic(Binary::Sub, t, number(t, 0), v, nullptr);
}

Value FunctionLowering::evaluate_cast(Expression *e)
{
    Type *from = used_type(e->left), *to = e->type;
    Value v = evaluate(e->left);
    if (from == to)
        return v;
    /* (an `enum E { }` has no value to cast) */
    if (from->is(Type::Kind::Adt) && from->adt->variants.empty()) {
        b.trap();
        return anything(to, {});
    }
    if (from->is(Type::Kind::Definition))
        v = b.symbol_address(crate.function_symbol(from));
    /* (a slice's pointer as an element's) */
    if (from->is(Type::Kind::Pointer) && form_of(from) == Form::Memory &&
        form_of(to) == Form::Scalar)
        v = open_fat(v).address;
    if (from->is(Type::Kind::Adt) && from->adt->has_wide_tag) {
        Type *number = types.named(from->adt->representation.number);
        v = wide_discriminant(from, v);
        if (to->is_wide())
            return v;
        return convert_number(v, number, to);
    }
    if (from->is(Type::Kind::Adt) && program.layout_of(from).is_single) {
        v = b.integer(
            vir::Type::I64,
            from->adt->variants[program.layout_of(from).largest].value);
        from = types.isize;
    }
    if (form_of(to) != Form::Scalar && !to->is_wide() && !to->is_quad())
        return v;
    return cast_number(v, from, to);
}

/* ---- all of them ---- */

Location first_place(const Expression &e)
{
    const Expression *from = &e;
    while (from->left && !has_opened(*from) &&
           (from->kind == Expression::Kind::Binary ||
            from->kind == Expression::Kind::CompoundAssign ||
            from->kind == Expression::Kind::Assign ||
            from->kind == Expression::Kind::MethodCall ||
            from->kind == Expression::Kind::Field ||
            from->kind == Expression::Kind::Index ||
            from->kind == Expression::Kind::Try ||
            from->kind == Expression::Kind::Cast))
        from = from->left;
    if (from != &e && has_opened(*from))
        return from->opened;
    return from->at;
}

Value FunctionLowering::evaluate(Expression *e, Value into)
{
    /* code that is not reached is checked, not made; its value still has
       the form its user expects */
    if (b.is_terminated())
        return anything(used_type(e), into);
    const Location outer = current;
    current = place_of(*e);
    program.working_at = e->at;
    program.works_on_constant = notes_places;
    const uint32_t around = noted;
    if (notes_places) {
        noted = crate.noted_place(first_place(*e));
        b.location(noted);
    }
    const Reason why = reason;
    reason = Reason::Name;
    const Value made = evaluate_adjusted(e, into);
    reason = why;
    current = outer;
    noted = around;
    if (notes_places)
        b.location(noted);
    return made;
}

Value FunctionLowering::evaluate_adjusted(Expression *e, Value into)
{
    switch (e->adjustment) {
    case Adjustment::None:
        return evaluate_kind(e, into);
    case Adjustment::Read: {
        Value v = evaluate_kind(e, {});
        Type *t = e->type;
        for (uint32_t i = 0; i < e->adjusted_count; i++) {
            t = t->element;
            v = load(t, v);
        }
        return v;
    }
    case Adjustment::Dereference: {
        Value v = evaluate_kind(e, {});
        Type *t = e->type;
        for (const DereferenceStep &step : e->steps) {
            for (uint32_t i = 0; i < step.reads; i++) {
                t = t->element;
                v = load(t, v);
            }
            if (step.callee) {
                v = call_function(step.callee, &v, {});
                t = program.lowered_signature(step.callee).result;
            } else {
                v = box_pointer(t->element, v);
                t = types.pointer(t->element->arguments[0], true);
            }
        }
        for (uint32_t i = 0; i < e->adjusted_count; i++) {
            t = t->element;
            v = load(t, v);
        }
        return v;
    }
    case Adjustment::Share: {
        const Value whole = spill(e->type, evaluate_kind(e, {}));
        const Value v = load(e->adjusted, whole);
        if (form_of(e->adjusted) != Form::Memory)
            return v;
        if (!into.id)
            into = slot_of(e->adjusted);
        store(e->adjusted, into, v);
        return into;
    }
    case Adjustment::Unsize:
        if (e->type->is(Type::Kind::Adt))
            return unsize_struct(evaluate_kind(e, {}), e->type, e->adjusted,
                                 into);
        return unsize(evaluate_kind(e, {}), e->type->element,
                      e->adjusted->element, into);
    case Adjustment::FunctionValue:
        if (e->type->is(Type::Kind::Closure))
            return b.symbol_address(crate.pointed_closure_symbol(e->type));
        return b.symbol_address(crate.function_symbol(e->type));
    case Adjustment::Diverges:
        evaluate_kind(e, {});
        return anything(e->adjusted, into);
    }
    return {};
}

Value FunctionLowering::evaluate_kind(Expression *e, Value into)
{
    switch (e->kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Float:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
        return evaluate_number(e);
    case Expression::Kind::String:
    case Expression::Kind::CString:
        return make_fat(b.symbol_address(crate.object.string(e->text)),
                        size_constant(e->text.count), into);
    case Expression::Kind::ByteString:
        return b.symbol_address(crate.object.string(e->text));
    case Expression::Kind::Path:
        return evaluate_path(e, into);
    case Expression::Kind::Dereference:
    case Expression::Kind::Field:
    case Expression::Kind::Index:
        return moved(e, into);
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
        return evaluate_unary(e, into);
    case Expression::Kind::Box:
        return evaluate_box(e, into);
    case Expression::Kind::Borrow:
        if (e->is_raw)
            return borrow_raw(e->left, e->is_mutable, into);
        return borrow(e->left, e->is_mutable, into);
    case Expression::Kind::Binary:
        return evaluate_binary(e, into);
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr: {
        Label yes = b.label(), no = b.label(), end = b.label();
        Value made = make_slot(1, 1);
        condition(e, yes, no);
        b.place(yes);
        store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 1));
        b.branch(end);
        b.place(no);
        store_scalar(Scalar::Bool, made, b.integer(vir::Type::I32, 0));
        b.place(end);
        return load_scalar(Scalar::Bool, made);
    }
    case Expression::Kind::Assign:
        return evaluate_assign(e);
    case Expression::Kind::CompoundAssign:
        return evaluate_compound(e);
    case Expression::Kind::Cast:
        return evaluate_cast(e);
    case Expression::Kind::Call:
        return evaluate_call(e, into);
    case Expression::Kind::MethodCall:
        return evaluate_method_call(e, into);
    case Expression::Kind::Range:
        return evaluate_range(e, into);
    case Expression::Kind::Tuple:
    case Expression::Kind::Array:
        return evaluate_parts(e, into);
    case Expression::Kind::Repeat:
        return evaluate_repeat(e, into);
    case Expression::Kind::Struct:
        return evaluate_struct(e, into);
    case Expression::Kind::Block:
        return evaluate_block(e->block, into);
    case Expression::Kind::Constant:
        return constant_at(crate.block_symbol(*e), e->type, into);
    case Expression::Kind::If:
        return evaluate_if(e, into);
    case Expression::Kind::Let: /* (a condition's: condition()) */
        return {};
    case Expression::Kind::While:
    case Expression::Kind::Loop:
        return evaluate_loop(e, into);
    case Expression::Kind::For:
        lower_for(e);
        return {};
    case Expression::Kind::Match:
        return evaluate_match(e, into);
    case Expression::Kind::Return:
    case Expression::Kind::Break:
    case Expression::Kind::Continue:
        return evaluate_jump(e);
    case Expression::Kind::Try:
        return evaluate_try(e, into);
    case Expression::Kind::Await:
        return evaluate_await(e, into);
    case Expression::Kind::Yield:
        return evaluate_yield(e, into);
    case Expression::Kind::Closure:
        return evaluate_closure(e, into);
    }
    return {};
}

} // namespace rust

} // extern "C++"
