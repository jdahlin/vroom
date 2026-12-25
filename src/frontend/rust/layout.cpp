/*
 * layout.cpp: how a type is laid out in memory (reference.type-layout).
 *
 * A struct is laid out as C lays it out, in the order of its declaration,
 * which the reference leaves open for one without repr(C).  An enum is its
 * tag, of the smallest integer type that has all its discriminants, and
 * behind it each variant's fields, laid out as a struct's; with repr(C) the
 * tag is an int and the variants' fields a union of structs behind it.  An
 * enum such as Option<&T>, of a reference or function pointer or nothing, has
 * no tag (core's Option documentation, "Representation").
 */
#include <algorithm>
#include <array>

#include "program.h"

namespace rust
{

using codegen::gen::Scalar;

static uint64_t rounded_up(uint64_t size, uint64_t align)
{
    return (size + align - 1) / align * align;
}

/* the largest object: past it a size computed from it might wrap */
constexpr uint64_t largest_size = uint64_t{1} << 40;

void Program::place_fields(OwnedArray<FieldLayout> &fields, uint64_t from,
                           Layout &in, uint32_t packed)
{
    /* (reported: only its shape is wanted) */
    if (has_infinite_type)
        return;
    uint64_t at = from;
    for (FieldLayout &field : fields) {
        const Layout &of = layout_of(field.type);
        uint32_t align = of.align;
        if (packed)
            align = std::min(align, packed);
        field.offset = rounded_up(at, align);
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
    return convert(*v.fields[i].type, environment_of_adt(adt));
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

void Program::number_variants(Adt &a)
{
    if (a.is_numbered)
        return;
    a.is_numbered = true;
    int64_t next = 0, least = 0, greatest = 0;
    Type *number = types.isize;
    if (a.representation.number)
        number = types.named(a.representation.number);
    for (Variant &v : a.variants) {
        if (v.discriminant) {
            Bits bits = 0;
            if (evaluate_whole(*v.discriminant, number, {.module = a.module},
                               bits) != Evaluation::Done)
                unit.unsupported(v.discriminant->at,
                                 "this expression as a discriminant");
            next = static_cast<int64_t>(bits);
        }
        for (const Variant &other : a.variants)
            if (other.index < v.index && other.value == next)
                unit.error(v.at, "E0081",
                           "discriminant value `%lld` assigned more than once",
                           static_cast<long long>(next));
        v.value = next;
        least = std::min(least, next);
        greatest = std::max(greatest, next);
        next++;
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
    if (a.representation.number) {
        a.tag = scalar_of(*number);
        /* (derives compare two as an isize) */
        if (!number->is_signed && number->bits == Type::wide_bits / 2 &&
            least < 0 && (a.derives & (derive::PartialOrd | derive::Ord)))
            unit.unsupported(a.at, "comparing a discriminant this large");
        if (number->bits < Type::wide_bits / 2 &&
            greatest >> (number->bits - int{number->is_signed}))
            unit.error(a.at, "E0370", "enum discriminant overflowed");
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

/* a part of t that is never 0: where it is, in an enum of a t */
bool Program::find_nonzero(Type *t, Layout &in)
{
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Function))
        return true;
    /* (core's NonNull, NonZeroU8 and so on) */
    if (t->is(Type::Kind::Adt) && t->adt->is_never_null) {
        const Type *own = types.known(field_type(t, t->adt->variants[0], 0));
        const bool is_number = own->is(Type::Kind::Integer);
        in.is_niche_wide = is_number && own->is_wide();
        if (in.is_niche_wide)
            in.niche = Scalar::U64;
        else if (is_number)
            in.niche = scalar_of(*own);
        return own->is(Type::Kind::Pointer) || is_number;
    }
    if (!t->is(Type::Kind::Tuple) &&
        (!t->is(Type::Kind::Adt) || t->adt->is_enum || t->adt->is_union ||
         is_lang(*t, "unsafe_cell")))
        return false;
    const Layout &layout = layout_of(t);
    if (has_infinite_type || layout.variants.empty())
        return false;
    for (const FieldLayout &part : layout.variants[0])
        if (find_nonzero(part.type, in)) {
            in.niche_offset += part.offset;
            return true;
        }
    return false;
}

/* the one field of an enum that needs no tag: the other variant has none */
bool Program::is_nullable(Type *t, Layout &made)
{
    const Adt &a = *t->adt;
    if (!a.is_enum || a.representation.is_c || a.representation.number ||
        a.variants.count != 2)
        return false;
    for (const Variant &v : a.variants)
        if (v.value != v.index)
            return false;
    uint32_t with = 0;
    if (a.variants[0].fields.empty())
        with = 1;
    if (a.variants[with].fields.count != 1 ||
        !a.variants[1 - with].fields.empty())
        return false;
    Type *field = types.known(field_type(t, a.variants[with], 0));
    made.is_tagless = find_nonzero(field, made);
    made.pointer_variant = with;
    return made.is_tagless;
}

/* what has no size at the end of a t: t itself, or the last field of a struct
   and so on; null if t has a size */
Type *Program::unsized_tail(Type *t)
{
    t = TypeTable::known(t);
    if (t->is_unsized())
        return t;
    if (!t->is(Type::Kind::Adt) || t->adt->is_enum || t->adt->is_union ||
        t->adt->variants[0].fields.empty())
        return nullptr;
    if (t->tail)
        return *t->tail;
    const Variant &v = t->adt->variants[0];
    /* (what is in itself has been reported, or will be) */
    t->tail = nullptr;
    Type *tail = unsized_tail(field_type(t, v, v.fields.count - 1));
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
        if (element.size && t->length > largest_size / element.size)
            unit.error({}, "E0080", "an array type is too big for the target");
        else
            made->size = element.size * t->length;
        return made;
    }
    case Type::Kind::Tuple:
        for (Type *element : t->arguments)
            fields.append({.type = element});
        place_fields(fields, 0, *made, 0);
        variants.append(unit.pool.list(fields));
        break;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            fields.append({.type = c.type});
        place_fields(fields, 0, *made, 0);
        variants.append(unit.pool.list(fields));
        break;
    case Type::Kind::Adt: {
        uint64_t tag_size = 0;
        made->packed = t->adt->representation.packed;
        if (t->adt->is_enum && !t->adt->variants.empty()) {
            number_variants(*t->adt);
            if (!is_nullable(t, *made))
                tag_size = codegen::gen::scalar_size(t->adt->tag);
            made->align =
                static_cast<uint32_t>(std::max<uint64_t>(tag_size, 1));
            made->size = tag_size;
        }
        if (t->adt->is_enum && t->adt->representation.is_c) {
            for (const Variant &v : t->adt->variants)
                for (uint32_t i = 0; i < v.fields.count; i++) {
                    Type *field = field_type(t, v, i);
                    if (!has_infinite_type)
                        made->align =
                            std::max(made->align, layout_of(field).align);
                }
            tag_size = rounded_up(tag_size, made->align);
        }
        for (const Variant &v : t->adt->variants) {
            fields.resize(0);
            for (uint32_t i = 0; i < v.fields.count; i++)
                fields.append({.type = field_type(t, v, i)});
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
                place_fields(fields, tag_size, *made, made->packed);
            }
            variants.append(unit.pool.list(fields));
        }
        made->align = std::max(made->align, t->adt->representation.align);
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
    made->size = rounded_up(made->size, made->align);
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
    t->is_laying_out = true;
    layout_depth++;
    Layout *made = laid_out(t);
    layout_depth--;
    t->is_laying_out = false;
    if (!t->layout)
        t->layout = made;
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

/* core::mem::offset_of: a field of a field..., an enum's behind its variant */
uint64_t Program::offset_of(const FieldOffset &e, const Environment &in)
{
    Type *t = types.resolve(convert(*e.of, in), false);
    uint64_t offset = 0;
    for (uint32_t i = 0; i < e.parts.count; i++) {
        const Expression *part = e.parts[i];
        const bool is_enum = t->is(Type::Kind::Adt) && t->adt->is_enum;
        uint32_t variant = 0, field = 0;
        if (is_enum) {
            const List<Variant> &variants = t->adt->variants;
            while (variant < variants.count &&
                   variants[variant].name != part->name)
                variant++;
            if (variant < variants.count && i + 1 < e.parts.count)
                part = e.parts[++i];
            else
                variant = variants.count;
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
            no_field(*part, t);
            return 0;
        }
        /* (a constant's own check has its module) */
        if (v && in.module && !sees(in.module, v->fields[field].visibility))
            unit.error(part->at, "E0616", "field `%.*s` is private",
                       unit.length_of(part->name), unit.text_of(part->name));
        const FieldLayout &at = layout_of(t).variants[variant][field];
        offset += at.offset;
        t = types.resolve(at.type, false);
    }
    return offset;
}

} // namespace rust
