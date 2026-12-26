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
#include <algorithm>
#include <array>

#include "common/bytes.h"
#include "program.h"

namespace rust
{

using codegen::gen::Scalar;

/* the fields' numbers in the order that `order` asks for, of those that are
   aligned as much the one with the most values left first, so that an enum
   around them has room behind it */
void Program::order_fields(const OwnedArray<FieldLayout> &fields,
                           FieldOrder order, OwnedArray<uint32_t> &out)
{
    for (uint32_t i = 0; i < fields.size(); i++)
        out.push_back(i);
    if (order == FieldOrder::Declared)
        return;
    size_t count = out.size();
    if (order == FieldOrder::KeepsLast && count)
        count--;
    for (size_t i = 1; i < count; i++) {
        const uint32_t moved = out[i];
        const Layout &own = layout_of(fields[moved].type);
        size_t to = i;
        while (to > 0) {
            const Layout &other = layout_of(fields[out[to - 1]].type);
            bool goes_before = other.align < own.align;
            if (order == FieldOrder::AlignedLast)
                goes_before = other.align > own.align;
            if (other.align == own.align)
                goes_before = other.niche.count() < own.niche.count();
            if (!goes_before)
                break;
            out[to] = out[to - 1];
            to--;
        }
        out[to] = moved;
    }
}

void Program::place_fields(OwnedArray<FieldLayout> &fields, uint64_t from,
                           Layout &in, FieldOrder order)
{
    /* (reported: only its shape is wanted) */
    if (has_infinite_type)
        return;
    uint64_t at = from;
    OwnedArray<uint32_t> placed;
    order_fields(fields, order, placed);
    for (const uint32_t number : placed) {
        FieldLayout &field = fields[number];
        const Layout &of = layout_of(field.type);
        uint32_t align = of.align;
        if (in.packed)
            align = std::min(align, in.packed);
        field.offset = valign_up(at, align);
        at = field.offset + of.size;
        in.align = std::max(in.align, align);
    }
    in.size = std::max(in.size, at);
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
                unit.error(v.discriminant->at, "E0080",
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
        if (a.derives & (derive::PartialOrd | derive::Ord))
            unit.unsupported(a.at, "comparing a discriminant this large");
        return;
    }
    if (a.representation.number) {
        a.tag = scalar_of(*number);
        /* (derives compare two as an isize) */
        if (!number->is_signed && number->bits == Type::wide_bits / 2 &&
            least < 0 && (a.derives & (derive::PartialOrd | derive::Ord)))
            unit.unsupported(a.at, "comparing a discriminant this large");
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

/* the one of the fields' that leaves the most values */
Niche Program::niche_among(const List<FieldLayout> &fields)
{
    Niche best;
    for (const FieldLayout &field : fields) {
        Niche own = layout_of(field.type).niche;
        own.offset += field.offset;
        if (own.count() > best.count())
            best = own;
    }
    return best;
}

/* the values of a's tag, from the least to the greatest: as signed numbers
   where those of an unsigned #[repr] are fewer so */
Niche Program::tag_values(const Adt &a)
{
    int64_t least = a.variants[0].value, greatest = least;
    for (const Variant &v : a.variants) {
        least = std::min(least, v.value);
        greatest = std::max(greatest, v.value);
    }
    Niche tag{.scalar = unsigned_scalar(a.tag)};
    tag.first = static_cast<uint64_t>(least) & tag.mask();
    tag.last = static_cast<uint64_t>(greatest) & tag.mask();
    if (!a.representation.number || tag.scalar != a.tag)
        return tag;
    constexpr uint32_t bits_per_byte = 8, all_bits = 64;
    const uint32_t unused =
        all_bits - bits_per_byte * codegen::gen::scalar_size(tag.scalar);
    least = INT64_MAX;
    greatest = INT64_MIN;
    for (const Variant &v : a.variants) {
        const int64_t value =
            static_cast<int64_t>(static_cast<uint64_t>(v.value) << unused) >>
            unused;
        least = std::min(least, value);
        greatest = std::max(greatest, value);
    }
    Niche wrapped = tag;
    wrapped.first = static_cast<uint64_t>(least) & tag.mask();
    wrapped.last = static_cast<uint64_t>(greatest) & tag.mask();
    if (wrapped.count() >= tag.count())
        return wrapped;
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
        return niche_among(layout.variants[0]);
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
        return niche_among(layout.variants[0]);
    if (layout.is_single)
        return niche_among(layout.variants[layout.largest]);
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
    return tag_values(a);
}

/* no value of t can be made: one of its parts is `!` or an enum without
   variants */
bool Program::is_uninhabited(Type *t, uint32_t level)
{
    constexpr uint32_t deepest = 20;
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Never))
        return true;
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
        for (const Variant &v : t->adt->variants) {
            bool is_absent = false;
            for (uint32_t i = 0; i < v.fields.count && !is_absent; i++)
                is_absent = is_uninhabited(placed_type(t, v, i), level + 1);
            found = found && is_absent;
        }
    }
    return found;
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
        bool is_absent = false;
        for (uint32_t i = 0; i < v.fields.count && !is_absent; i++)
            is_absent = is_uninhabited(placed_type(t, v, i), 0);
        for (uint32_t i = 0; i < v.fields.count && is_absent; i++)
            is_absent = !layout_of(placed_type(t, v, i)).size;
        if (is_absent)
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

/* the enum t without a tag, if it is smaller so; its variants' fields */
bool Program::fill_niche(Type *t, Layout &made,
                         OwnedArray<List<FieldLayout>> &variants)
{
    const Adt &a = *t->adt;
    if (a.representation.is_c || a.representation.number ||
        a.variants.count < 2)
        return false;
    OwnedArray<Layout> parts;
    uint64_t tagged_size = 0;
    Layout tagged;
    for (const Variant &v : a.variants) {
        if (v.value != v.index)
            return false;
        OwnedArray<FieldLayout> fields;
        for (uint32_t i = 0; i < v.fields.count; i++)
            fields.push_back({.type = placed_type(t, v, i)});
        place_fields(fields, codegen::gen::scalar_size(a.tag), tagged,
                     FieldOrder::AlignedLast);
        Layout part;
        place_fields(fields, 0, part, FieldOrder::AlignedFirst);
        part.size = valign_up(part.size, part.align);
        if (parts.empty() || part.size >= parts[made.largest].size)
            made.largest = v.index;
        parts.push_back(part);
        variants.push_back(unit.pool.list(fields));
    }
    tagged_size = valign_up(std::max<uint64_t>(tagged.size, 1), tagged.align);
    if (has_infinite_type)
        return false;
    made.first_empty = uint32_t{made.largest == 0};
    uint32_t last_empty = a.variants.count - 1;
    if (last_empty == made.largest)
        last_empty--;
    made.empty_count = last_empty - made.first_empty + 1;
    made.tag = niche_among(variants[made.largest]);
    const Layout &largest = parts[made.largest];
    if (made.tag.count() < made.empty_count || tagged_size <= largest.size)
        return false;
    for (uint32_t i = 0; i < parts.size(); i++) {
        made.align = std::max(made.align, parts[i].align);
        if (i == made.largest || parts[i].size <= made.tag.offset)
            continue;
        const uint64_t behind = valign_up(made.tag.end(), parts[i].align);
        if (behind + parts[i].size > largest.size)
            return false;
        for (FieldLayout &field : variants[i])
            field.offset += behind;
    }
    made.size = largest.size;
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
        if (element.size && t->length > largest_object / element.size)
            unit.error({}, "E0080", "an array type is too big for the target");
        else
            made->size = element.size * t->length;
        return made;
    }
    case Type::Kind::Tuple:
        for (Type *element : t->arguments)
            fields.push_back({.type = element});
        if (unsized_tail(t))
            place_fields(fields, 0, *made, FieldOrder::KeepsLast);
        else
            place_fields(fields, 0, *made, FieldOrder::AlignedFirst);
        variants.push_back(unit.pool.list(fields));
        break;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            fields.push_back({.type = c.type});
        place_fields(fields, 0, *made, FieldOrder::AlignedFirst);
        variants.push_back(unit.pool.list(fields));
        if (t->is_coroutine())
            lay_out_coroutine(t, variants[0], *made);
        break;
    case Type::Kind::Adt: {
        uint64_t tag_size = 0;
        made->packed = t->adt->representation.packed;
        if (t->adt->is_enum && !t->adt->variants.empty()) {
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
            tag_size = valign_up(tag_size, made->align);
        }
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
                place_fields(fields, tag_size, *made, order);
            }
            variants.push_back(unit.pool.list(fields));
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
    made->size = valign_up(made->size, made->align);
    made->variants = unit.pool.list(variants);
    return made;
}

const Layout &Program::layout_of(Type *t)
{
    if (t->layout) {
        meets_packed = meets_packed || t->layout->packed != 0;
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
    Layout *made = nullptr;
    if (t->is_coroutine())
        made = coroutine_layout(t);
    else
        made = laid_out(t);
    made->niche = niche_of(t, *made);
    layout_depth--;
    t->is_laying_out = false;
    if (!t->layout)
        t->layout = made;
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
uint64_t Program::offset_of(const FieldOffset &e, const Environment &in,
                            OwnedArray<Type *> *parts)
{
    Type *t = types.resolve(convert(*e.of, in), false);
    uint64_t offset = 0;
    for (uint32_t i = 0; i < e.parts.count; i++) {
        const Expression *part = e.parts[i];
        const bool is_enum = t->is(Type::Kind::Adt) && t->adt->is_enum;
        uint32_t variant = 0, field = 0;
        if (is_enum) {
            if (in.module)
                unit.gate(*in.module->root(), e.at, "offset_of_enum",
                          "using enums in offset_of is experimental");
            const List<Variant> &variants = t->adt->variants;
            while (variant < variants.count &&
                   variants[variant].name != part->name)
                variant++;
            if (variant == variants.count || i + 1 == e.parts.count) {
                no_field_of_variant(*part, *t, variant < variants.count);
                return 0;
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
            return 0;
        }
        /* (a constant's own check has its module) */
        if (v && in.module && !sees(in.module, v->fields[field].visibility))
            unit.error(part->at, "E0616", "field `%.*s` is private",
                       unit.length_of(part->name), unit.text_of(part->name));
        if (v)
            unit.require_stable(e.at, v->fields[field].at, *v->adt->module);
        const FieldLayout &at = layout_of(t).variants[variant][field];
        offset += at.offset;
        /* (a layout has no parameters in it) */
        if (v)
            t = types.resolve(field_type(t, *v, field), false);
        else
            t = types.resolve(at.type, false);
        if (parts)
            parts->push_back(t);
    }
    return offset;
}

} // namespace rust
