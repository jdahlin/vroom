/*
 * field-types.cpp: field_of!(T, a), a type that stands for a field of T: core's
 * FieldRepresentingType<T, VARIANT, FIELD> with their numbers, and the trait
 * Field that says what it is of (feature field_projections).
 */
module;

#include <array>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

Type *Program::converted_field(const FieldOffset &e, const Environment &in)
{
    if (e.of->kind == TypeSyntax::Kind::Inferred) {
        unit.error(e.of->at, nullptr, "cannot use `_` in this position");
        return types.unknown();
    }
    Type *t = types.resolve(convert(*e.of, in), false);
    const bool has_fields = t->is(Type::Kind::Tuple) ||
                            (t->is(Type::Kind::Adt) && !t->adt->is_external);
    if (t->is(Type::Kind::Unknown) || e.parts.empty())
        return types.unknown();
    if (!has_fields) {
        const Spelled name(types, t);
        if (t->is(Type::Kind::Array))
            unit.error(e.of->at, nullptr,
                       "type `%s` is not yet supported in `field_of!`",
                       name.c_str());
        else
            unit.error(e.of->at, nullptr, "type `%s` doesn't have fields",
                       name.c_str());
        return types.unknown();
    }
    uint32_t i = 0, variant = 0, field = 0;
    if (e.parts.count >
        1 + static_cast<uint32_t>(t->is(Type::Kind::Adt) && t->adt->is_enum)) {
        unit.error(e.at, nullptr,
                   "`field_of!` only supports a single field or a variant with "
                   "a field");
        return types.unknown();
    }
    if (!find_field(t, e, in, i, variant, field))
        return types.unknown();
    Type *number = types.named(unit.intern("u32"));
    const std::array<Type *, 3> arguments = {t, types.constant(number, variant),
                                             types.constant(number, field)};
    return types.adt(lang_adt("field_representing_type"),
                     unit.pool.list(arguments.data(), arguments.size()));
}

Type *Program::type_of_field(Type &t, Name name)
{
    Type *base = types.resolve(t.arguments[0], false);
    if (unit.is_named(name, "Base"))
        return base;
    const uint64_t variant = TypeTable::known(t.arguments[1])->length;
    const auto field =
        static_cast<uint32_t>(TypeTable::known(t.arguments[2])->length);
    if (base->is(Type::Kind::Tuple))
        return base->arguments[field];
    return field_type(base, base->adt->variants[static_cast<uint32_t>(variant)],
                      field);
}

Match Program::satisfies_field(Type &t)
{
    if (!is_lang(t, "field_representing_type"))
        return Match::None;
    const Type *base = TypeTable::known(t.arguments[0]);
    if (base->is(Type::Kind::Unknown) ||
        TypeTable::known(t.arguments[2])->is(Type::Kind::Unknown))
        return Match::Several;
    if (base->is(Type::Kind::Tuple)) {
        if (unsized_tail(t.arguments[0]))
            return Match::None;
        return Match::One;
    }
    if (!base->is(Type::Kind::Adt) || base->adt->is_enum ||
        base->adt->is_union || base->adt->representation.packed ||
        unsized_tail(t.arguments[0]))
        return Match::None;
    return Match::One;
}

uint64_t Program::offset_of_field(Type &t)
{
    return layout_of(t.arguments[0])
        .variants
            [static_cast<uint32_t>(TypeTable::known(t.arguments[1])->length)]
            [static_cast<uint32_t>(TypeTable::known(t.arguments[2])->length)]
        .offset;
}

} // namespace rust

} // extern "C++"
