/*
 * lower-patterns.cpp: patterns tested and their variables bound, one test
 * after the other in the order the arms are written.
 */
module;

#include <stdint.h>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* goes on where condition holds */
void FunctionLowering::test(Value condition, Label no)
{
    Label yes = b.label();
    b.branch_if(condition, yes, no);
    b.place(yes);
}

/* the discriminant of the enum at address */
Value FunctionLowering::load_tag(Type *t, Value address)
{
    const Layout &layout = program.layout_of(t);
    if (layout.is_single)
        return b.integer(codegen::gen::scalar_type(layout.own_tag),
                         t->adt->variants[layout.largest].value);
    if (t->adt->has_wide_tag) {
        Value index = size_constant(0);
        for (const Variant &v : t->adt->variants)
            if (v.index)
                index = b.select(wide_compare(Compare::Eq, types.usize, address,
                                              wide_number(v.bits)),
                                 size_constant(v.index), index);
        return index;
    }
    if (!layout.is_tagless)
        return load_scalar(layout.own_tag, address);
    const Scalar scalar = layout.tag.scalar;
    const auto at = static_cast<int64_t>(layout.tag.offset);
    Value value = load_scalar(scalar, b.offset(address, at));
    if (layout.tag.is_wide)
        value = combine(Binary::Or, value,
                        load_scalar(scalar, b.offset(address, at + 8)));
    const Value first =
        b.integer(value.type, static_cast<int64_t>(layout.first_value));
    if (t->adt->variants.count == 2) {
        Compare is_one = Compare::Ne;
        if (!layout.largest)
            is_one = Compare::Eq;
        return b.compare(is_one, value, first, false);
    }
    /* Layout::variant_at */
    Value number = combine(Binary::Sub, value, first);
    constexpr uint64_t most = UINT32_MAX;
    if (layout.tag.mask() < most)
        number = combine(
            Binary::And, number,
            b.integer(number.type, static_cast<int64_t>(layout.tag.mask())));
    const Value is_empty = b.compare(
        Compare::Lt, number, b.integer(number.type, layout.empty_count), false);
    number = b.convert(number, scalar, Scalar::U32);
    number = combine(Binary::Add, number,
                     b.integer(vir::Type::I32, layout.first_empty));
    return b.select(is_empty, number,
                    b.integer(vir::Type::I32, layout.largest));
}

/* its variant's discriminant, as an isize */
Value FunctionLowering::discriminant(Type *t, Value address)
{
    if (t->is_coroutine())
        program.layout_of(t);
    if (t->is_coroutine()) {
        const ClosureType &c = *t->closure;
        return b.convert(
            load_scalar(c.state_scalar,
                        b.offset(address, static_cast<int64_t>(c.state))),
            Scalar::U32, Scalar::I64);
    }
    if (!t->is(Type::Kind::Adt) || !t->adt->is_enum || t->adt->variants.empty())
        return size_constant(0);
    const Layout &layout = program.layout_of(t);
    if (layout.is_single)
        return size_constant(
            static_cast<uint64_t>(t->adt->variants[layout.largest].value));
    Scalar tag = layout.own_tag;
    if (layout.is_tagless)
        tag = Scalar::I32;
    return b.convert(load_tag(t, address), tag, Scalar::I64);
}

/* ... as an isize that is less than another's if it is */
Value FunctionLowering::ordered_discriminant(Type *t, Value address)
{
    if (!t->is(Type::Kind::Adt) || !t->adt->is_enum || t->adt->variants.empty())
        return discriminant(t, address);
    const Adt &a = *t->adt;
    if (a.tag == Scalar::U64)
        return combine(Binary::Xor, discriminant(t, address),
                       b.integer(vir::Type::I64, INT64_MIN));
    if (!a.has_wide_tag)
        return discriminant(t, address);
    const bool is_signed = Program::number_of(a, types)->is_signed;
    const Value index = load_tag(t, address);
    Value rank = size_constant(0);
    for (const Variant &v : a.variants) {
        uint32_t below = 0;
        for (const Variant &other : a.variants) {
            const bool is_flipped =
                is_signed && (other.bits >> 127) != (v.bits >> 127);
            below += static_cast<uint32_t>((other.bits < v.bits) != is_flipped);
        }
        rank = b.select(
            b.compare(Compare::Eq, index, size_constant(v.index), false),
            size_constant(below), rank);
    }
    return rank;
}

/* ... of an enum whose are of 128 bits */
Value FunctionLowering::wide_discriminant(Type *t, Value address)
{
    const Layout &layout = program.layout_of(t);
    if (layout.is_single)
        return wide_number(t->adt->variants[layout.largest].bits);
    return make_wide(open_wide(address));
}

Value FunctionLowering::local_slot(Local *local)
{
    if (local->slot_of != self) {
        local->slot_of = self;
        /* (it may get its value in a block of its scope) */
        const Layout &layout = program.layout_of(local->type);
        if (local->is_late && layout.size)
            local->slot = b.slot(layout.size, layout.align);
        else
            local->slot = slot_of(local->type);
        local->room = 0;
        for (uint32_t i = 0; i < rooms.size(); i++) {
            if (rooms[i].address.id != local->slot.id)
                continue;
            local->room = i + 1;
            local->turn = rooms[i].turn;
        }
    }
    check_room(*local);
    return local->slot;
}

void FunctionLowering::keep_parameter(Pattern *p, Type *t, Value address)
{
    if (p->kind != Pattern::Kind::Binding || p->element || p->binds_reference ||
        form_of(t) != Form::Memory || !is_large(program.layout_of(t).size) ||
        resumption.frame.id || p->local->slot_of == self)
        return;
    p->local->slot = address;
    p->local->slot_of = self;
    p->local->room = 0;
}

void FunctionLowering::match_at(Pattern *p, Type *t, const Reached &at,
                                Label no)
{
    if (!at.parted) {
        match_pattern(p, t, at.address, no);
        return;
    }
    OwnedArray<HeldPart> parts;
    find_parts(*at.parted, p, parts);
    for (const HeldPart &one : parts)
        match_pattern(one.pattern, one.type, held_at(*one.held).address, no);
}

void FunctionLowering::take_at(Pattern *p, Type *t, const Reached &at)
{
    if (!at.parted) {
        take(p, t, at.address, at.owned);
        return;
    }
    OwnedArray<HeldPart> parts;
    find_parts(*at.parted, p, parts);
    for (const HeldPart &one : parts)
        take(one.pattern, one.type, held_at(*one.held).address,
             owned_local(one.held, false));
}

Reached FunctionLowering::matched_at(Expression *e)
{
    if (is_parted(*e))
        return {.parted = e};
    if (const Value whole = captured_whole(*e); whole.id)
        return {.address = whole};
    Reached at = reach(e);
    if (program.unsized_tail(used_type(e)))
        return {.address = reference_to(at, {})};
    if (!at.owned)
        at.owned = owned_place(e);
    return at;
}

/* what p names, its value at address: a copy of it, or its address */
void FunctionLowering::bind(Pattern *p, Type *t, Value address)
{
    Value slot = local_slot(p->local);
    if (p->binds_reference && program.unsized_tail(t))
        store(p->local->type, slot, address);
    else if (p->binds_reference)
        store_scalar(Scalar::Ptr, slot, address);
    else
        store(t, slot, load(t, address));
}

void FunctionLowering::match_all(Pattern *p, Type *t, Value address)
{
    if (b.is_terminated())
        return;
    if (p->kind == Pattern::Kind::Binding && !p->element) {
        bind(p, t, address);
        return;
    }
    Label never = b.label(), end = b.label();
    match_pattern(p, t, address, never);
    b.branch(end);
    b.place(never);
    b.trap();
    b.place(end);
}

/* [a, rest @ .., b] of an array at address, or of the slice it refers to */
void FunctionLowering::match_slice(Pattern *p, Type *t, Value address, Label no)
{
    uint32_t count = p->fields.count;
    for (const FieldPattern &f : p->fields)
        if (f.is_rest)
            count--;
    const bool is_array = t->is(Type::Kind::Array);
    Reached whole{.address = address};
    if (is_array) {
        whole.length = size_constant(t->length);
    } else {
        whole = open_fat(address);
        Compare how = Compare::Eq;
        if (p->has_rest)
            how = Compare::Ge;
        if (count || !p->has_rest)
            test(b.compare(how, whole.length, size_constant(count), false), no);
    }
    const uint64_t stride = program.layout_of(t->element).size;
    for (const FieldPattern &f : p->fields) {
        Value index = size_constant(f.position);
        if (f.from_end && !is_array)
            index = b.binary(Binary::Sub, whole.length,
                             size_constant(f.from_end), false, false);
        Value at = b.offset(
            whole.address,
            b.binary(Binary::Mul, index, size_constant(stride), false, false));
        if (!f.is_rest) {
            match_pattern(f.pattern, t->element, at, no);
            continue;
        }
        Type *rest = t;
        if (is_array)
            rest = types.array(t->element, t->length - count);
        else
            at = make_fat(at,
                          b.binary(Binary::Sub, whole.length,
                                   size_constant(count), false, false),
                          {});
        match_pattern(f.pattern, rest, at, no);
    }
}

/* the references that p binds, matched against a place that may be packed */
void FunctionLowering::require_aligned(const Expression &matched,
                                       const Pattern &p)
{
    if (!CrateLowering::is_place(matched))
        return;
    if (const uint32_t packed = packed_around(matched))
        require_aligned(p, used_type(&matched), packed);
}

/* the references that p, of a packed type's field, binds */
void FunctionLowering::require_aligned(const Pattern &p, Type *t,
                                       uint32_t packed)
{
    if (p.peeled || p.kind == Pattern::Kind::Reference ||
        p.kind == Pattern::Kind::Dereferenced)
        return;
    if (p.kind == Pattern::Kind::Binding && p.binds_reference &&
        !program.unsized_tail(t) && program.layout_of(t).align > packed)
        unit.error(p.at, "E0793",
                   "reference to field of packed struct is unaligned");
    if (p.element)
        require_aligned(*p.element, t, packed);
    for (const Pattern *one : p.alternatives)
        require_aligned(*one, t, packed);
    for (const FieldPattern &f : p.fields) {
        Type *part = t;
        if (p.kind == Pattern::Kind::Slice) {
            if (!f.is_rest)
                part = t->element;
        } else {
            uint32_t variant = 0;
            if (p.variant)
                variant = p.variant->index;
            part = program.layout_of(t).variants[variant][f.position].type;
        }
        require_aligned(*f.pattern, part, packed);
    }
}

void FunctionLowering::match_pattern(Pattern *p, Type *t, Value address,
                                     Label no)
{
    for (uint32_t i = 0; i < p->peeled; i++) {
        address = load(t, address);
        t = t->element;
    }
    if (p->known) {
        match_pattern(p->known, t, address, no);
        return;
    }
    switch (p->kind) {
    case Pattern::Kind::Wildcard:
        return;
    case Pattern::Kind::Binding:
        if (p->element)
            match_pattern(p->element, t, address, no);
        bind(p, t, address);
        return;
    case Pattern::Kind::Reference:
        match_pattern(p->element, t->element, load(t, address), no);
        return;
    case Pattern::Kind::Dereferenced: {
        if (!p->callee) {
            match_pattern(p->element, t->arguments[0], box_pointer(t, address),
                          no);
            return;
        }
        Type *callee = p->callee;
        const Value to = call_function(callee, &address, {});
        match_pattern(p->element,
                      program.lowered_signature(callee).result->element, to,
                      no);
        return;
    }
    case Pattern::Kind::Or: {
        if (p->tried != Pattern::every) {
            match_pattern(p->alternatives[p->tried], t, address, no);
            return;
        }
        Label yes = b.label();
        for (uint32_t i = 0; i < p->alternatives.count; i++) {
            bool is_last = i + 1 == p->alternatives.count;
            Label next = no;
            if (!is_last)
                next = b.label();
            match_pattern(p->alternatives[i], t, address, next);
            b.branch(yes);
            if (!is_last)
                b.place(next);
        }
        b.place(yes);
        return;
    }
    case Pattern::Kind::Tuple: {
        const Layout &layout = program.layout_of(t);
        for (const FieldPattern &f : p->fields) {
            const FieldLayout &field = layout.variants[0][f.position];
            match_pattern(f.pattern, field.type,
                          b.offset(address, static_cast<int64_t>(field.offset)),
                          no);
        }
        return;
    }
    case Pattern::Kind::Slice:
        match_slice(p, t, address, no);
        return;
    case Pattern::Kind::Literal:
    case Pattern::Kind::Range:
    case Pattern::Kind::Path:
        if (!p->variant)
            break;
        [[fallthrough]];
    case Pattern::Kind::TupleStruct:
    case Pattern::Kind::Struct: {
        const Variant &v = *p->variant;
        if (t->adt->is_enum && t->adt->variants.count > 1) {
            Value tag = load_tag(t, address);
            test(b.compare(Compare::Eq, tag, b.integer(tag.type, v.value),
                           false),
                 no);
        }
        const Layout &layout = program.layout_of(t);
        const List<FieldLayout> &fields = layout.variants[v.index];
        const bool is_unsized = program.unsized_tail(t) != nullptr;
        for (const FieldPattern &f : p->fields) {
            const FieldLayout &field = fields[f.position];
            if (is_unsized) {
                const Reached part = field_of(t, open_fat(address), f.position);
                Value at = part.address;
                if (program.unsized_tail(field.type))
                    at = reference_to(part, {});
                match_pattern(f.pattern, field.type, at, no);
                continue;
            }
            if (layout.packed)
                require_aligned(*f.pattern, field.type, layout.packed);
            match_pattern(f.pattern, field.type,
                          b.offset(address, static_cast<int64_t>(field.offset)),
                          no);
        }
        return;
    }
    }
    /* (check_pattern: a str is compared by a reference to it) */
    if (t->is(Type::Kind::Str))
        t = types.reference(t, false);
    Value v = load(t, address);
    if (t->is(Type::Kind::Float) && p->kind == Pattern::Kind::Range) {
        Compare up_to = Compare::Le;
        if (p->excludes_last)
            up_to = Compare::Lt;
        if (p->first)
            test(compare_numbers(Compare::Ge, t, v, evaluate(p->first)), no);
        if (p->last)
            test(compare_numbers(up_to, t, v, evaluate(p->last)), no);
        return;
    }
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Float)) {
        test(equals(t, v, evaluate(p->first)), no);
        return;
    }
    if (t->is(Type::Kind::Pointer)) {
        const Value address_of = convert_number(
            size_constant(static_cast<uint64_t>(p->low)), types.usize, t);
        test(equals(t, v, address_of), no);
        return;
    }
    VCHECK(t->is(Type::Kind::Integer) || t->is(Type::Kind::Bool) ||
           t->is(Type::Kind::Character));
    if (p->low == p->high) {
        test(compare_numbers(Compare::Eq, t, v, number(t, p->low)), no);
        return;
    }
    /* (an end that every value is past needs no test) */
    bool from_least = !p->low, to_greatest = false;
    if (t->is(Type::Kind::Integer)) {
        from_least = p->low == integer_least(*t);
        to_greatest = p->high == integer_greatest(*t);
    }
    if (!from_least)
        test(compare_numbers(Compare::Ge, t, v, number(t, p->low)), no);
    if (!to_greatest)
        test(compare_numbers(Compare::Le, t, v, number(t, p->high)), no);
}

} // namespace rust

} // extern "C++"
