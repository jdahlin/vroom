/*
 * layout.cpp: how a type is laid out in memory (reference.type-layout).
 *
 * A struct is laid out as C lays it out, in the order of its declaration,
 * which the reference leaves open for one without repr(C).  An enum is its
 * tag, of the smallest integer type that has all its discriminants, and
 * behind it each variant's fields, laid out as a struct's; with repr(C) the
 * tag is an int and the variants' fields a union of structs behind it.  An
 * enum has no tag where its largest variant has a scalar that is never some
 * values, enough for the other variants: Option<&T>, Option<bool>
 * (core's Option documentation, "Representation").
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

using codegen::gen::Scalar;

/* what decides where a field is, the first number first */
struct FieldKey {
    uint64_t group, niche, offset;

    bool goes_before(const FieldKey &other) const
    {
        if (group != other.group)
            return group < other.group;
        if (niche != other.niche)
            return niche < other.niche;
        return offset < other.offset;
    }
};

/* the fields' numbers in the order that `order` asks for: grouped by their
   alignment, or that which their size allows ([u8; 4] is with those aligned to
   4).  In a group the one with the most values left goes first, or last where
   at_end is set, so that an enum around them has room behind or before it */
void Program::order_fields(const OwnedArray<FieldLayout> &fields,
                           const Placing &how, bool at_end,
                           OwnedArray<uint32_t> &out)
{
    for (uint32_t i = 0; i < fields.size(); i++)
        out.push_back(i);
    if (how.order == FieldOrder::Declared)
        return;
    size_t count = out.size();
    if (how.order == FieldOrder::KeepsLast && count)
        count--;
    uint64_t most_aligned = 1, most_left = 0;
    for (size_t i = 0; i < count; i++) {
        const Layout &own = layout_of(fields[i].type);
        most_aligned = std::max<uint64_t>(most_aligned, own.align);
        most_left = std::max(most_left, own.niche.count());
    }
    OwnedArray<FieldKey> keys;
    for (size_t i = 0; i < count; i++) {
        const Layout &own = layout_of(fields[i].type);
        const uint64_t left = own.niche.count();
        uint64_t aligned = std::max<uint64_t>(own.align, own.size);
        aligned &= -aligned;
        if (how.packed)
            aligned = std::min(own.align, how.packed);
        else if (most_left && !at_end)
            aligned = std::min(aligned, most_aligned);
        else if (most_left && left == most_left)
            aligned = own.align;
        FieldKey key{.group = ~aligned, .niche = ~left, .offset = 0};
        if (how.order == FieldOrder::AlignedLast) {
            key.group = aligned;
            key.niche = left;
        } else if (at_end) {
            key.niche = left;
            if (left)
                key.offset = ~(own.size - own.niche.end());
        } else if (left) {
            key.offset = own.niche.offset;
        }
        keys.push_back(key);
    }
    for (size_t i = 1; i < count; i++) {
        const uint32_t moved = out[i];
        size_t to = i;
        for (; to > 0 && keys[moved].goes_before(keys[out[to - 1]]); to--)
            out[to] = out[to - 1];
        out[to] = moved;
    }
}

Program::Placed Program::place_once(OwnedArray<FieldLayout> &fields,
                                    const Placing &how, bool at_end)
{
    Placed made{.end = how.from};
    if (how.from)
        made.align = static_cast<uint32_t>(how.from & -how.from);
    OwnedArray<uint32_t> placed;
    order_fields(fields, how, at_end, placed);
    for (const uint32_t number : placed) {
        FieldLayout &field = fields[number];
        const Layout &of = layout_of(field.type);
        uint32_t align = of.align;
        if (how.packed)
            align = std::min(align, how.packed);
        field.offset = common::valign_up(made.end, align);
        made.end = std::min(field.offset + of.size, largest_object);
        made.align = std::max(made.align, align);
        if (!made.first_align && (of.size || of.align > 1))
            made.first_align = of.align;
    }
    return made;
}

/* A second way, with the most values left at the end, is taken when that is
   further from the start than the first way has it from both ends */
Program::Placed Program::place_fields(OwnedArray<FieldLayout> &fields,
                                      const Placing &how)
{
    /* (reported: only its shape is wanted) */
    if (has_infinite_type)
        return {.end = how.from};
    const Placed first = place_once(fields, how, false);
    if (how.order == FieldOrder::KeepsLast || fields.size() < 2)
        return first;
    const Niche niche = niche_among(fields.data(), fields.size(), false);
    const uint64_t size =
        common::valign_up(first.end, std::max(first.align, how.least_align));
    if (!niche.count() || !niche.offset || niche.end() >= size)
        return first;
    OwnedArray<FieldLayout> others;
    for (const FieldLayout &field : fields)
        others.push_back(field);
    Placed second = place_once(others, how, true);
    const uint64_t offset =
        niche_among(others.data(), others.size(), true).offset;
    if (offset <= niche.offset || offset <= size - niche.end())
        return first;
    for (uint32_t i = 0; i < fields.size(); i++)
        fields[i].offset = others[i].offset;
    second.is_at_end = true;
    return second;
}

static constexpr uint32_t widest_tag = 16;

/* the tag where no field is before first_align: it takes that room (of 16 bytes
   the first half) */
static Scalar widened(Scalar tag, uint32_t first_align)
{
    if (first_align > widest_tag ||
        first_align <= codegen::gen::scalar_size(tag))
        return tag;
    const bool is_signed =
        tag == Scalar::I8 || tag == Scalar::I16 || tag == Scalar::I32;
    switch (first_align) {
    case 2:
        if (is_signed)
            return Scalar::I16;
        return Scalar::U16;
    case 4:
        if (is_signed)
            return Scalar::I32;
        return Scalar::U32;
    default:
        if (is_signed)
            return Scalar::I64;
        return Scalar::U64;
    }
}

/* ... and what has no size and is right behind the tag is behind that */
static void widen_tag(OwnedArray<List<FieldLayout>> &variants, uint64_t size,
                      uint32_t first_align)
{
    if (first_align > widest_tag || first_align <= size)
        return;
    for (List<FieldLayout> &fields : variants)
        for (FieldLayout &field : fields)
            if (field.offset <= size)
                field.offset = first_align;
}

void Program::place_whole(OwnedArray<FieldLayout> &fields, const Placing &how,
                          Layout &made)
{
    const Placed placed = place_fields(fields, how);
    made.size = placed.end;
    made.align = placed.align;
    made.is_at_end = placed.is_at_end;
}

Environment Program::environment_of_adt(Type *adt)
{
    return {.inner = adt->adt->generics,
            .arguments = adt->arguments,
            .self = adt,
            .module = adt->adt->module};
}

Type *Program::field_type(Type *adt, const Variant &v, uint32_t i)
{
    Type *made = convert(*v.fields[i].type, environment_of_adt(adt));
    /* (an alias's opaque type is only one where it is checked) */
    if (checker || adt->has_parameter)
        return made;
    return types.erase(made);
}

/* ... whose size matters */
Type *Program::placed_type(Type *adt, const Variant &v, uint32_t i)
{
    return types.erase(field_type(adt, v, i));
}

bool Program::is_plain_enum(const Type &t)
{
    if (!t.is(Type::Kind::Adt) || !t.adt->is_enum || t.adt->variants.empty())
        return false;
    bool is_plain = true;
    for (const Variant &v : t.adt->variants)
        is_plain = is_plain && v.fields.empty();
    return is_plain;
}

Type *Program::number_of(const Adt &a, TypeTable &types)
{
    if (a.representation.number)
        return types.named(a.representation.number);
    return types.isize;
}

/* (one may be written with another of the enum's: X = Self::Y as isize) */
Evaluation Program::number_of_variant(Adt &a, uint32_t v, Type *number,
                                      Bits &bits)
{
    uint32_t from = v;
    while (from && !a.variants[from].discriminant)
        from--;
    Variant &stated = a.variants[from];
    bits = 0;
    Evaluation done = Evaluation::Done;
    if (stated.discriminant && stated.is_numbering) {
        unit.error(stated.at, "E0391",
                   "cycle detected when evaluating the discriminant of `%.*s`",
                   unit.length_of(stated.name), unit.text_of(stated.name));
        return done;
    }
    if (stated.discriminant &&
        is_stated_as(*stated.discriminant, number, {.module = a.module})) {
        stated.is_numbering = true;
        done = evaluate_whole(*stated.discriminant, number,
                              {.module = a.module}, bits);
        stated.is_numbering = false;
    }
    bits += v - from;
    return done;
}

/* an enum's of 128 bits */
void Program::number_wide(Adt &a, Variant &v, Type *number)
{
    if (number_of_variant(a, v.index, number, v.bits) != Evaluation::Done)
        unit.unsupported(v.at, "this expression as a discriminant");
    for (const Variant &other : a.variants)
        if (other.index < v.index && other.bits == v.bits)
            unit.error(a.at, "E0081",
                       "a discriminant's value is assigned more than once");
}

/* as a number of `bits` bits, or of the 64 there is room for */
static int64_t wrapped(int64_t value, const Type &number)
{
    constexpr uint32_t most = 64;
    if (number.bits >= most)
        return value;
    const uint32_t unused = most - number.bits;
    const uint64_t moved = static_cast<uint64_t>(value) << unused;
    if (number.is_signed)
        return static_cast<int64_t>(moved) >> unused;
    return static_cast<int64_t>(moved >> unused);
}

/* the literal that e is, if number has no such value; else null */
static const Expression *too_large(const Expression &e, const Type &number)
{
    const bool is_negated = e.kind == Expression::Kind::Negate;
    const Expression *literal = &e;
    if (is_negated)
        literal = e.left;
    if (literal->kind != Expression::Kind::Integer || literal->suffix)
        return nullptr;
    Bits greatest = integer_greatest(number);
    if (is_negated && number.is_signed)
        greatest++;
    if (literal->value > greatest)
        return literal;
    return nullptr;
}

/* a variant without a discriminant; whether one before it has the greatest,
   which is reported */
bool Program::number_after(const Adt &a, const Variant &v, const Type &number,
                           int64_t &next)
{
    if (!v.index || a.has_wide_tag)
        return false;
    const int64_t before = next - 1;
    next = wrapped(next, number);
    const auto last =
        static_cast<int64_t>(static_cast<uint64_t>(integer_greatest(number)));
    if (before == last)
        unit.error(v.at, "E0370", "enum discriminant overflowed");
    return before == last;
}

void Program::number_variants(Adt &a)
{
    if (a.is_numbered)
        return;
    a.is_numbered = true;
    int64_t next = 0, least = 0, greatest = 0;
    Type *number = number_of(a, types);
    a.has_wide_tag = number->is_wide();
    uint32_t failures = unit.failures();
    for (Variant &v : a.variants) {
        if (v.discriminant) {
            Bits bits = 0;
            const Expression *literal = too_large(*v.discriminant, *number);
            Evaluation done = Evaluation::Done;
            if (literal && v.discriminant == literal)
                bits = literal->value;
            else if (literal)
                bits -= literal->value;
            else
                done = number_of_variant(a, v.index, number, bits);
            if (done == Evaluation::Overflow)
                unit.error(failure_place(v.discriminant->at), "E0080",
                           "evaluation of constant value failed");
            else if (done != Evaluation::Done)
                unit.unsupported(v.discriminant->at,
                                 "this expression as a discriminant");
            next = wrapped(static_cast<int64_t>(bits), *number);
        } else {
            failures +=
                static_cast<uint32_t>(number_after(a, v, *number, next));
        }
        if (a.has_wide_tag) {
            number_wide(a, v, number);
            next = v.index;
        }
        for (const Variant &other : a.variants)
            if (other.index < v.index && other.value == next &&
                unit.failures() == failures)
                unit.error(a.at, "E0081",
                           "discriminant value `%lld` assigned more than once",
                           static_cast<long long>(next));
        v.value = next;
        least = std::min(least, next);
        greatest = std::max(greatest, next);
        next++;
    }
    for (const Variant &v : a.variants) {
        const Expression *literal = nullptr;
        if (v.discriminant && unit.failures() == failures)
            literal = too_large(*v.discriminant, *number);
        if (literal && !literal->may_overflow)
            unit.lint(Lint::OverflowingLiterals, literal->at,
                      "literal out of range for `%s`",
                      Spelled(types, number).c_str());
    }
    struct TagRow {
        Scalar scalar;
        int64_t least, greatest;
    };
    static constexpr auto tags = std::to_array<TagRow>({
        {.scalar = Scalar::U8, .least = 0, .greatest = UINT8_MAX},
        {.scalar = Scalar::I8, .least = INT8_MIN, .greatest = INT8_MAX},
        {.scalar = Scalar::U16, .least = 0, .greatest = UINT16_MAX},
        {.scalar = Scalar::I16, .least = INT16_MIN, .greatest = INT16_MAX},
        {.scalar = Scalar::U32, .least = 0, .greatest = UINT32_MAX},
        {.scalar = Scalar::I32, .least = INT32_MIN, .greatest = INT32_MAX},
        {.scalar = Scalar::I64, .least = INT64_MIN, .greatest = INT64_MAX},
    });
    if (a.has_wide_tag) {
        a.tag = Scalar::I64;
        return;
    }
    if (a.representation.number) {
        a.tag = scalar_of(*number);
        return;
    }
    for (const TagRow &row : tags) {
        /* (C's int) */
        if (a.representation.is_c && row.scalar != Scalar::U32 &&
            row.scalar != Scalar::I32)
            continue;
        if (least >= row.least && greatest <= row.greatest) {
            a.tag = row.scalar;
            return;
        }
    }
    if (a.representation.is_c)
        unit.unsupported(a.at, "a discriminant that is no C int");
}

/* of the scalar's size, and without a sign */
static Scalar unsigned_scalar(Scalar s)
{
    switch (s) {
    case Scalar::I8:
        return Scalar::U8;
    case Scalar::I16:
        return Scalar::U16;
    case Scalar::I32:
        return Scalar::U32;
    case Scalar::I64:
        return Scalar::U64;
    default:
        return s;
    }
}

/* core's NonNull, NonZeroU8 and so on: a struct of one scalar */
Niche Program::niche_of_scalar(const Adt &a, Type *field)
{
    if (field->is(Type::Kind::Pointer))
        return {.first = 1};
    if (!field->is(Type::Kind::Integer) && !field->is(Type::Kind::Character))
        return {};
    if (field->is_wide())
        return {.scalar = Scalar::U64, .is_wide = true, .first = 1};
    Niche made{.scalar = unsigned_scalar(scalar_of(*field))};
    made.last = made.mask();
    if (!a.values) {
        made.first = 1;
        return made;
    }
    /* a..=b, or ..b | a.. */
    const Pattern *from = a.values, *to = a.values;
    if (a.values->kind == Pattern::Kind::Or) {
        to = a.values->alternatives[0];
        from = a.values->alternatives[a.values->alternatives.count - 1];
    }
    const Environment in{.module = a.module};
    Bits first = 0, last = made.mask();
    if ((from->first &&
         evaluate_whole(*from->first, field, in, first) != Evaluation::Done) ||
        (to->last &&
         evaluate_whole(*to->last, field, in, last) != Evaluation::Done))
        return {};
    if (to->last && to->excludes_last)
        last--;
    made.first = static_cast<uint64_t>(first) & made.mask();
    made.last = static_cast<uint64_t>(last) & made.mask();
    return made;
}

/* the one of the fields' that leaves the most values: of several the first, or
   the last */
Niche Program::niche_among(const FieldLayout *fields, size_t count, bool last)
{
    Niche best;
    for (size_t n = 0; n < count; n++) {
        /* (in the order they are in memory) */
        Niche own = layout_of(fields[n].type).niche;
        own.offset += fields[n].offset;
        const bool is_behind = own.offset > best.offset;
        if (own.count() > best.count() ||
            (own.count() && own.count() == best.count() && is_behind == last))
            best = own;
    }
    return best;
}

/* the values of a tag: all but the longest run of numbers that are none.  Those
   of variants without values are none (reference.type-layout says nothing of
   it) */
Niche Program::tag_values(Type *t, Scalar stored)
{
    const Adt &a = *t->adt;
    const Type &number = *number_of(a, types);
    OwnedArray<uint64_t> values;
    /* (so that signed ones are in their order) */
    uint64_t sign = 0;
    if (number.is_signed)
        sign = uint64_t{1} << 63;
    for (const Variant &v : a.variants) {
        if (!a.representation.is_c && has_no_value(t, v))
            continue;
        const uint64_t value = static_cast<uint64_t>(v.value) ^ sign;
        size_t to = values.size();
        values.push_back(value);
        for (; to > 0 && values[to - 1] > value; to--)
            values[to] = values[to - 1];
        values[to] = value;
    }
    Niche tag{.scalar = unsigned_scalar(stored)};
    if (values.empty())
        values.push_back(sign);
    uint64_t greatest = UINT64_MAX;
    if (number.bits < 64)
        greatest = (uint64_t{1} << number.bits) - 1;
    if (number.is_signed)
        greatest >>= 1;
    const size_t end = values.size() - 1;
    uint64_t longest = 0;
    for (size_t i = 0; i < end; i++) {
        const uint64_t between = values[i + 1] - values[i];
        if (between < longest)
            continue;
        longest = between;
        tag.last = (values[i] ^ sign) & tag.mask();
        tag.first = (values[i + 1] ^ sign) & tag.mask();
    }
    if (greatest - (values[end] - values[0]) >= longest) {
        tag.last = (values[end] ^ sign) & tag.mask();
        tag.first = (values[0] ^ sign) & tag.mask();
    }
    return tag;
}

/* the first of `count` values that n never is, for an enum around it: one is
   the closest to 0, several are behind the last unless 0 would be among the
   values used */
static uint64_t first_unused(const Niche &n, uint32_t count)
{
    const uint64_t mask = n.mask();
    const uint64_t before = (n.first - count) & mask;
    const uint64_t behind = (n.last + 1) & mask;
    if (count == 1) {
        const uint64_t down = std::min(before, (0 - before) & mask);
        const uint64_t up = std::min(behind, (0 - behind) & mask);
        if (up < down || (n.first == 0 && n.last == 1))
            return behind;
        return before;
    }
    if (n.first > n.last)
        return behind;
    if (n.first <= mask - n.last) {
        if (count <= n.first)
            return before;
        return behind;
    }
    const uint64_t end = (n.last + count) & mask;
    if (end && end <= n.last)
        return before;
    return behind;
}

/* what layout, a t's, leaves for an enum around it */
Niche Program::niche_of(Type *t, const Layout &layout)
{
    constexpr uint64_t last_character = 0x10FFFF;
    if (has_infinite_type)
        return {};
    switch (t->kind) {
    case Type::Kind::Bool:
        return {.scalar = Scalar::U8, .last = 1};
    case Type::Kind::Character:
        return {.scalar = Scalar::U32, .last = last_character};
    case Type::Kind::Reference:
    case Type::Kind::Function:
        return {.first = 1};
    case Type::Kind::Array:
        if (!t->length)
            return {};
        return layout_of(t->element).niche;
    case Type::Kind::Closure:
        /* (a coroutine that has ended has nothing in its captures) */
        if (t->is_coroutine())
            return {};
        [[fallthrough]];
    case Type::Kind::Tuple:
        return niche_among(layout.variants[0].items, layout.variants[0].count,
                           layout.is_at_end);
    case Type::Kind::Adt:
        break;
    default:
        return {};
    }
    const Adt &a = *t->adt;
    if (a.is_union || is_lang(*t, "unsafe_cell") || a.variants.empty())
        return {};
    if (a.is_never_null || a.values)
        return niche_of_scalar(a,
                               types.known(placed_type(t, a.variants[0], 0)));
    if (!a.is_enum)
        return niche_among(layout.variants[0].items, layout.variants[0].count,
                           layout.is_at_end);
    if (layout.is_single)
        return niche_among(layout.variants[layout.largest].items,
                           layout.variants[layout.largest].count,
                           layout.is_at_end);
    if (a.has_wide_tag)
        return {};
    if (layout.is_tagless) {
        Niche left = layout.tag;
        /* (before the first, or behind the last) */
        if (layout.value_of(layout.first_empty + layout.empty_count) ==
            left.first)
            left.first = layout.first_value;
        else
            left.last =
                layout.value_of(layout.first_empty + layout.empty_count - 1);
        return left;
    }
    return tag_values(t, layout.own_tag);
}

/* no value of t can be made: one of its parts is `!` or an enum without
   variants */
bool Program::is_uninhabited(Type *t, uint32_t level)
{
    constexpr uint32_t deepest = 20;
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Never))
        return true;
    if (t->inhabited != Type::Inhabited::Unasked)
        return t->inhabited == Type::Inhabited::No;
    if (level > deepest)
        return false;
    bool found = false;
    if (t->is(Type::Kind::Tuple)) {
        for (Type *element : t->arguments)
            found = found || is_uninhabited(element, level + 1);
    } else if (t->is(Type::Kind::Array)) {
        found = t->length && is_uninhabited(t->element, level + 1);
    } else if (t->is(Type::Kind::Adt) && !t->adt->is_union) {
        found = true;
        for (const Variant &v : t->adt->variants)
            found = found && has_no_value(t, v, level + 1);
    }
    /* (a type's parts may be of the same types over and over) */
    if (!t->is_open()) {
        t->inhabited = Type::Inhabited::Yes;
        if (found)
            t->inhabited = Type::Inhabited::No;
    }
    return found;
}

/* whether a reference or box may be an address of such bytes: it need not be of
   an object where that has no bytes */
bool Program::may_be_address(Type *to, uint8_t byte)
{
    if (!byte)
        return false;
    if (to->is(Type::Kind::Slice))
        to = to->element;
    else if (unsized_tail(to))
        return to->is(Type::Kind::Str);
    else if (layout_of(to).size)
        return false;
    return layout_of(to).align == 1;
}

/* whether a t of such bytes may be, as rustc takes it: neither the elements of
   an array nor the variants of an enum are asked */
bool Program::may_be_filled(Type *t, uint8_t byte)
{
    t = TypeTable::known(t);
    if (is_box(*t))
        return may_be_address(TypeTable::known(t->arguments[0]), byte);
    if (t->is(Type::Kind::Pointer))
        return !TypeTable::known(t->element)->is(Type::Kind::Object);
    if (t->is(Type::Kind::Reference))
        return may_be_address(TypeTable::known(t->element), byte);
    const bool is_adt = t->is(Type::Kind::Adt);
    if (t->is(Type::Kind::Array) || (is_adt && t->adt->is_union))
        return true;
    const Layout &own = layout_of(t);
    const bool is_enum = is_adt && t->adt->is_enum;
    const bool is_one = !is_enum || own.is_single;
    if (is_one && own.largest < own.variants.count)
        for (const FieldLayout &field : own.variants[own.largest])
            if (!may_be_filled(field.type, byte))
                return false;
    const bool is_limited = is_adt && (t->adt->is_never_null || t->adt->values);
    const bool has_fields =
        is_adt || t->is(Type::Kind::Tuple) || t->is(Type::Kind::Closure);
    /* (a number, or an enum's tag) */
    const Niche &niche = own.niche;
    if (!niche.count() || (is_one && has_fields && !is_limited))
        return true;
    constexpr uint64_t every_byte = 0x0101010101010101;
    const uint64_t value = (every_byte * byte) & niche.mask();
    return ((value - niche.first) & niche.mask()) <=
           ((niche.last - niche.first) & niche.mask());
}

/* one of the fields of v, a variant of t, is of a type without values */
bool Program::has_no_value(Type *t, const Variant &v, uint32_t level)
{
    for (uint32_t i = 0; i < v.fields.count; i++)
        if (is_uninhabited(placed_type(t, v, i), level))
            return true;
    return false;
}

/* v, a variant of t, has no value and takes no room */
bool Program::is_absent(Type *t, const Variant &v)
{
    if (!has_no_value(t, v))
        return false;
    for (uint32_t i = 0; i < v.fields.count; i++) {
        const Layout &own = layout_of(placed_type(t, v, i));
        if (own.size || own.align > 1)
            return false;
    }
    return true;
}

/* all variants of the enum t but the one called present have no size and no
   value */
bool Program::is_single(Type *t, uint32_t &present)
{
    const Adt &a = *t->adt;
    if (a.representation.is_c || a.representation.number)
        return false;
    uint32_t count = 0;
    for (const Variant &v : a.variants) {
        if (is_absent(t, v))
            continue;
        present = v.index;
        count++;
    }
    return count < 2;
}

/* the last field of the struct a may be of a type without a size */
bool Program::may_lose_size(const Adt &a)
{
    bool found = false;
    for (const Generic &g : a.generics)
        found = found || g.may_be_unsized;
    return found;
}

/* the enum t without a tag, if it is smaller so, or as small and leaves more
   values; its variants' fields */
bool Program::fill_niche(Type *t, Layout &made,
                         OwnedArray<List<FieldLayout>> &variants)
{
    const Adt &a = *t->adt;
    if (a.representation.is_c || a.representation.number ||
        a.variants.count < 2)
        return false;
    OwnedArray<Placed> parts;
    const uint64_t tag_size = codegen::gen::scalar_size(a.tag);
    uint64_t tagged_size = tag_size;
    auto tagged_align = static_cast<uint32_t>(tag_size);
    uint32_t first_align = UINT32_MAX;
    for (const Variant &v : a.variants) {
        if (v.value != v.index)
            return false;
        OwnedArray<FieldLayout> fields;
        for (uint32_t i = 0; i < v.fields.count; i++)
            fields.push_back({.type = placed_type(t, v, i)});
        const Placed tagged = place_fields(
            fields, {.order = FieldOrder::AlignedLast, .from = tag_size});
        tagged_size = std::max(tagged_size, tagged.end);
        tagged_align = std::max(tagged_align, tagged.align);
        if (tagged.first_align)
            first_align = std::min(first_align, tagged.first_align);
        Placed part =
            place_fields(fields, {.least_align = a.representation.align});
        part.end = common::valign_up(part.end, part.align);
        if (parts.empty() || part.end >= parts[made.largest].end)
            made.largest = v.index;
        parts.push_back(part);
        variants.push_back(unit.pool.list(fields));
    }
    if (has_infinite_type)
        return false;
    tagged_size = common::valign_up(tagged_size, tagged_align);
    uint32_t first = UINT32_MAX, last = 0;
    for (const Variant &v : a.variants) {
        made.align = std::max(made.align, parts[v.index].align);
        if (v.index == made.largest || is_absent(t, v))
            continue;
        first = std::min(first, v.index);
        last = v.index;
    }
    if (first == UINT32_MAX)
        return false;
    made.first_empty = first;
    made.empty_count = last - first + 1;
    made.is_at_end = parts[made.largest].is_at_end;
    made.tag = niche_among(variants[made.largest].items,
                           variants[made.largest].count, made.is_at_end);
    made.size = common::valign_up(parts[made.largest].end, made.align);
    if (made.tag.count() < made.empty_count || tagged_size < made.size)
        return false;
    for (uint32_t i = 0; i < parts.size(); i++) {
        if (i == made.largest || parts[i].end <= made.tag.offset)
            continue;
        const uint64_t behind =
            common::valign_up(made.tag.end(), parts[i].align);
        if (behind + parts[i].end > made.size)
            return false;
        for (FieldLayout &field : variants[i])
            field.offset += behind;
    }
    if (tagged_size == made.size) {
        /* (a tag is as wide as there is room for) */
        const Niche tag = tag_values(t, widened(a.tag, first_align));
        if (tag.count() >= made.tag.count() - made.empty_count)
            return false;
    }
    made.first_value = first_unused(made.tag, made.empty_count);
    made.is_tagless = true;
    return true;
}

/* what has no size at the end of a t: t itself, or the last field of a struct
   and so on; null if t has a size */
Type *Program::unsized_tail(Type *t)
{
    t = TypeTable::known(t);
    if (t->is_unsized())
        return t;
    if (t->is(Type::Kind::Tuple) && !t->arguments.empty())
        return unsized_tail(t->arguments[t->arguments.count - 1]);
    if (!t->is(Type::Kind::Adt) || t->adt->is_enum || t->adt->is_union ||
        t->adt->variants[0].fields.empty())
        return nullptr;
    if (t->tail)
        return *t->tail;
    const Variant &v = t->adt->variants[0];
    /* (what is in itself has been reported, or will be) */
    t->tail = nullptr;
    /* (... which it may be with ever more arguments) */
    constexpr uint32_t deepest = 200;
    if (tail_depth > deepest)
        return nullptr;
    tail_depth++;
    Type *tail = unsized_tail(field_type(t, v, v.fields.count - 1));
    tail_depth--;
    if (t->has_unknown)
        t->tail.reset();
    else
        t->tail = tail;
    return tail;
}

Layout *Program::laid_out(Type *t)
{
    auto *made = unit.pool.make<Layout>();
    OwnedArray<FieldLayout> fields;
    OwnedArray<List<FieldLayout>> variants;
    constexpr uint64_t pointer_size = 8;
    switch (t->kind) {
    case Type::Kind::Bool:
        made->size = 1;
        break;
    case Type::Kind::Character:
        made->size = 4;
        break;
    case Type::Kind::Integer:
    case Type::Kind::Float:
        made->size = t->bits / 8;
        break;
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
        made->size = pointer_size;
        made->align = pointer_size;
        if (unsized_tail(t->element))
            made->size *= 2;
        return made;
    case Type::Kind::Function:
        made->size = pointer_size;
        break;
    case Type::Kind::Array: {
        if (has_infinite_type)
            return made;
        const Layout &element = layout_of(t->element);
        made->align = element.align;
        if (element.size && t->length >= largest_object / element.size)
            part_too_big = t;
        else
            made->size = element.size * t->length;
        return made;
    }
    case Type::Kind::Tuple:
        for (Type *element : t->arguments)
            fields.push_back({.type = element});
        /* (as if its last might have no size) */
        place_whole(fields, {.order = FieldOrder::KeepsLast}, *made);
        variants.push_back(unit.pool.list(fields));
        break;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            fields.push_back({.type = c.type});
        place_whole(fields, {}, *made);
        variants.push_back(unit.pool.list(fields));
        if (t->is_coroutine())
            lay_out_coroutine(t, variants[0], *made);
        break;
    case Type::Kind::Adt: {
        uint64_t tag_size = 0;
        made->packed = t->adt->representation.packed;
        if (t->adt->is_enum && !t->adt->variants.empty()) {
            /* (the only one's number may be of the size of all, and is not
               a part of it) */
            if (t->adt->variants.count > 1 || t->adt->representation.number ||
                t->adt->representation.is_c)
                number_variants(*t->adt);
            made->is_single = is_single(t, made->largest);
            if (!made->is_single && fill_niche(t, *made, variants))
                break;
            const Layout begun = *made;
            *made = {.packed = begun.packed, .is_single = begun.is_single};
            if (made->is_single)
                made->largest = begun.largest;
            variants.clear();
            if (!made->is_single)
                tag_size = codegen::gen::scalar_size(t->adt->tag);
            if (tag_size && t->adt->has_wide_tag)
                tag_size *= 2;
            made->align =
                static_cast<uint32_t>(std::max<uint64_t>(tag_size, 1));
            made->size = tag_size;
        }
        FieldOrder order = FieldOrder::AlignedFirst;
        if (t->adt->representation.is_c ||
            (t->adt->is_enum && t->adt->representation.number))
            order = FieldOrder::Declared;
        else if (tag_size)
            order = FieldOrder::AlignedLast;
        else if (!t->adt->is_enum &&
                 (unsized_tail(t) || may_lose_size(*t->adt)))
            order = FieldOrder::KeepsLast;
        if (t->adt->is_enum && t->adt->representation.is_c) {
            for (const Variant &v : t->adt->variants)
                for (uint32_t i = 0; i < v.fields.count; i++) {
                    Type *field = placed_type(t, v, i);
                    if (!has_infinite_type)
                        made->align =
                            std::max(made->align, layout_of(field).align);
                }
            tag_size = common::valign_up(tag_size, made->align);
        }
        uint32_t first_align = UINT32_MAX;
        for (const Variant &v : t->adt->variants) {
            fields.clear();
            for (uint32_t i = 0; i < v.fields.count; i++)
                fields.push_back({.type = placed_type(t, v, i)});
            if (t->adt->is_union) {
                for (FieldLayout &field : fields) {
                    if (has_infinite_type)
                        return made;
                    const Layout &own = layout_of(field.type);
                    made->size = std::max(made->size, own.size);
                    uint32_t align = own.align;
                    if (made->packed)
                        align = std::min(align, made->packed);
                    made->align = std::max(made->align, align);
                }
            } else {
                const Placed placed = place_fields(
                    fields, {.order = order,
                             .from = tag_size,
                             .packed = made->packed,
                             .least_align = t->adt->representation.align});
                made->size = std::max(made->size, placed.end);
                made->align = std::max(made->align, placed.align);
                if (placed.first_align)
                    first_align = std::min(first_align, placed.first_align);
                if (!t->adt->is_enum || v.index == made->largest)
                    made->is_at_end = placed.is_at_end;
            }
            variants.push_back(unit.pool.list(fields));
        }
        made->own_tag = t->adt->tag;
        if (order == FieldOrder::AlignedLast) {
            made->own_tag = widened(t->adt->tag, first_align);
            widen_tag(variants, tag_size, first_align);
        }
        made->align = std::max(made->align, t->adt->representation.align);
        /* (as an array of its own size, but for one that is packed: then of
           the largest power of two that divides it) */
        if (t->adt->representation.is_simd && made->size) {
            uint64_t align = std::bit_ceil(made->size);
            if (made->packed)
                align = made->size & -made->size;
            made->align = static_cast<uint32_t>(align);
        }
        break;
    }
    case Type::Kind::Slice:
        made->align = layout_of(t->element).align;
        return made;
    case Type::Kind::Str:
    case Type::Kind::Never:
    case Type::Kind::Definition:
    case Type::Kind::Parameter:
    case Type::Kind::Constant:
    case Type::Kind::Opaque:
    case Type::Kind::Object:
    case Type::Kind::Unknown:
        return made;
    }
    if (variants.empty())
        made->align = static_cast<uint32_t>(std::max<uint64_t>(made->size, 1));
    made->size = common::valign_up(made->size, made->align);
    made->variants = unit.pool.list(variants);
    return made;
}

/* t, which has more bytes than there are addresses */
void Program::refuse_size(Type &t)
{
    if (wants_shapes || has_refused_size)
        return;
    has_refused_size = true;
    const char *code = nullptr;
    if (works_on_constant)
        code = "E0080";
    const Spelled name(types, &t);
    unit.error(
        working_at, code,
        "values of the type `%s` are too big for the target architecture",
        name.c_str());
}

/* what only an instance of a repr(simd) type shows: how many lanes, and of
   what */
void Program::check_lanes(Type &t, const Layout &made)
{
    if (wants_shapes || unit.errors || made.variants.empty() ||
        made.variants[0].empty())
        return;
    const Type *array = TypeTable::known(made.variants[0][0].type);
    if (!array->is(Type::Kind::Array) ||
        !TypeTable::known(array->arguments[0])->is(Type::Kind::Constant))
        return;
    Type *element = TypeTable::known(array->element);
    const Spelled name(types, &t);
    const bool is_open = element->is(Type::Kind::Parameter) ||
                         element->has_unknown || element->has_parameter ||
                         element->is(Type::Kind::Opaque);
    /* (what is one number or pointer inside is a lane, too) */
    constexpr uint64_t largest = 16;
    const uint64_t size = layout_of(element).size;
    const bool is_lane = std::has_single_bit(size) && size <= largest &&
                         !element->is(Type::Kind::Tuple) &&
                         !element->is(Type::Kind::Array) &&
                         ((!element->is(Type::Kind::Pointer) &&
                           !element->is(Type::Kind::Reference)) ||
                          !unsized_tail(element->element));
    if (!array->length)
        unit.error(working_at, nullptr, "the SIMD type `%s` has zero elements",
                   name.c_str());
    else if (array->length > t.adt->representation.lanes)
        unit.error(working_at, nullptr,
                   "the SIMD type `%s` has more elements than the limit %u",
                   name.c_str(), t.adt->representation.lanes);
    else if (!is_lane && !is_open)
        unit.error(working_at, nullptr,
                   "monomorphising SIMD type `%s` with a non-primitive-scalar "
                   "(integer/float/pointer) element type `%s`",
                   name.c_str(), Spelled(types, element).c_str());
}

const Layout &Program::layout_of(Type *t)
{
    if (t->layout) {
        meets_packed = meets_packed || t->layout->packed != 0;
        if (t->layout->too_big) {
            part_too_big = t->layout->too_big;
            if (!layout_depth)
                refuse_size(*part_too_big);
        }
        return *t->layout;
    }
    if (t->has_parameter)
        return layout_of(types.erase(t));
    /* (a type is in itself, or in ever larger ones, through a struct or
       an enum of the crate) */
    constexpr uint32_t deepest = 400;
    bool is_declared = t->is(Type::Kind::Adt) && !t->adt->module->in_core;
    if (is_declared && !has_infinite_type &&
        (t->is_laying_out || layout_depth > deepest)) {
        unit.error(t->adt->at, "E0072",
                   "recursive type `%.*s` has infinite size",
                   unit.length_of(t->adt->name), unit.text_of(t->adt->name));
        has_infinite_type = true;
    }
    if (t->is_coroutine() && t->is_laying_out)
        return assumed_layout(*t);
    /* (... or through what an opaque type stands for, which is reported) */
    static const Layout none;
    if (layout_depth > 2 * deepest) {
        has_infinite_type = true;
        return none;
    }
    t->is_laying_out = true;
    layout_depth++;
    Type *outer_too_big = part_too_big;
    part_too_big = nullptr;
    Layout *made = nullptr;
    if (t->is_coroutine())
        made = coroutine_layout(t);
    else
        made = laid_out(t);
    if (t->is(Type::Kind::Adt) && t->adt->representation.is_simd)
        check_lanes(*t, *made);
    made->niche = niche_of(t, *made);
    layout_depth--;
    t->is_laying_out = false;
    if (!part_too_big && made->size >= largest_object)
        part_too_big = t;
    if (part_too_big) {
        made->too_big = part_too_big;
        made->size = 0;
        if (!layout_depth)
            refuse_size(*part_too_big);
    } else {
        part_too_big = outer_too_big;
    }
    if (!t->layout)
        t->layout = made;
    if (t->is(Type::Kind::Adt) && t->adt->is_enum && !has_infinite_type)
        number_variants(*t->adt);
    if (!open_coroutines.empty())
        laid.push_back(t);
    meets_packed = meets_packed || t->layout->packed != 0;
    return *t->layout;
}

bool names_field(const Variant &v, uint32_t i, const Expression &e)
{
    if (v.shape == Variant::Shape::Tuple)
        return !e.name && e.value == i;
    return v.fields[i].name == e.name;
}

/* e names none of t's */
void Program::no_field(const Expression &e, Type *t)
{
    if (t->is(Type::Kind::Adt) && t->adt->variants.count &&
        t->adt->variants[0].is_unfinished) {
        unit.hushed++;
        return;
    }
    Spelled spelled(types, t);
    if (e.name)
        unit.error(e.at, "E0609", "no field `%.*s` on type `%s`",
                   unit.length_of(e.name), unit.text_of(e.name),
                   spelled.c_str());
    else
        unit.error(e.at, "E0609", "no field `%llu` on type `%s`",
                   static_cast<unsigned long long>(e.value), spelled.c_str());
}

/* offset_of!(A, b), where A is an enum; is_there: b is a variant of it */
void Program::no_field_of_variant(const Expression &e, const Type &t,
                                  bool is_there)
{
    if (is_there)
        unit.error(e.at, "E0795",
                   "`%.*s` is an enum variant; expected field at end of "
                   "`offset_of`",
                   unit.length_of(e.name), unit.text_of(e.name));
    else
        unit.error(e.at, "E0599",
                   "no variant named `%.*s` found for enum "
                   "`%.*s`",
                   unit.length_of(e.name), unit.text_of(e.name),
                   unit.length_of(t.adt->name), unit.text_of(t.adt->name));
}

/* core::mem::offset_of: a field of a field..., an enum's behind its variant */
bool Program::find_field(Type *t, const FieldOffset &e, const Environment &in,
                         uint32_t &i, uint32_t &variant, uint32_t &field)
{
    const Expression *part = e.parts[i];
    if (t->is(Type::Kind::Adt) && t->adt->is_enum) {
        const List<Variant> &variants = t->adt->variants;
        while (variant < variants.count && variants[variant].name != part->name)
            variant++;
        if (variant == variants.count || i + 1 == e.parts.count) {
            no_field_of_variant(*part, *t, variant < variants.count);
            return false;
        }
        part = e.parts[++i];
    }
    const Variant *v = nullptr;
    if (t->is(Type::Kind::Adt) && variant < t->adt->variants.count)
        v = &t->adt->variants[variant];
    const bool is_tuple = t->is(Type::Kind::Tuple) && !part->name;
    uint32_t count = 0;
    if (is_tuple)
        count = t->arguments.count;
    else if (v)
        count = v->fields.count;
    while (field < count && ((is_tuple && field != part->value) ||
                             (v && !names_field(*v, field, *part))))
        field++;
    if (field == count) {
        if (!t->is(Type::Kind::Unknown))
            no_field(*part, t);
        return false;
    }
    /* (a constant's own check has its module) */
    if (v && in.module && !sees(in.module, v->fields[field].visibility))
        unit.error(part->at, "E0616", "field `%.*s` is private",
                   unit.length_of(part->name), unit.text_of(part->name));
    if (v)
        unit.require_stable(e.at, v->fields[field].at, *v->adt->module);
    return true;
}

uint64_t Program::offset_of(const FieldOffset &e, const Environment &in,
                            OwnedArray<Type *> *parts)
{
    Type *t = types.resolve(convert(*e.of, in), false);
    uint64_t offset = 0;
    for (uint32_t i = 0; i < e.parts.count; i++) {
        if (t->is(Type::Kind::Adt) && t->adt->is_enum && in.module)
            unit.gate(*in.module->root(), e.at, "offset_of_enum",
                      "using enums in offset_of is experimental");
        uint32_t variant = 0, field = 0;
        if (!find_field(t, e, in, i, variant, field))
            return 0;
        const FieldLayout &at = layout_of(t).variants[variant][field];
        offset += at.offset;
        if (t->is(Type::Kind::Adt))
            t->adt->variants[variant].fields[field].is_live = true;
        /* (a layout has no parameters in it) */
        if (t->is(Type::Kind::Adt))
            t = types.resolve(field_type(t, t->adt->variants[variant], field),
                              false);
        else
            t = types.resolve(at.type, false);
        if (parts)
            parts->push_back(t);
    }
    return offset;
}

} // namespace rust

} // extern "C++"
