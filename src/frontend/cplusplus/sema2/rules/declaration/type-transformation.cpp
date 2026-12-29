/*
 * type-transformation.cpp: [ext:clang_type_traits] clang's type
 * transformations; each is the member type of the class template of
 * <type_traits> ([meta.trans]) its name says.
 */
module;

#include <array>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema2
{

Analysed<Type> TypeTransformationRules::written(ClangTypeTransformation written)
{
    auto [keyword, operand] = syntax::type_transformation_parts(written);
    Optional<TypeTransformation> which;
    uint8_t at = 0;
    for (const char *name : type_transformation_names) {
        if (context.spells(keyword, name))
            which = static_cast<TypeTransformation>(at);
        at++;
    }
    if (!which || !operand)
        return context.not_yet(written, "ext.clang",
                               "this type transformation");
    auto type = DeclarationRules(context).only_type_id(operand);
    if (!type)
        return type.failure();
    return transformed(context.location(written), *which, *type);
}

/* [basic.type.qualifier]/3: "An array type whose elements are cv-qualified
   is also considered to have the same cv-qualifications as its elements":
   removed from an array, they are from its elements */
Type TypeTransformationRules::without(Type type, CvQualifiers removed)
{
    if (auto array = type.as_array()) {
        if (array->has_dependent_bound())
            return context.dependent_array_of(
                without(array->element(), removed),
                context.expression(array->dependent_bound()));
        if (!array->has_bound())
            return context.array_of(without(array->element(), removed),
                                    none_value);
        return context.array_of(without(array->element(), removed),
                                array->bound());
    }
    CvQualifiers left = type.qualifiers();
    left.const_ = left.const_ && !removed.const_;
    left.volatile_ = left.volatile_ && !removed.volatile_;
    left.restrict_ = left.restrict_ && !removed.restrict_;
    return type.unqualified().qualified(left);
}

/* [meta.trans.sign]: the signed or unsigned integer type of the operand's
   rank, or of its size (an enumeration, wchar_t, char8_t, ...: "the ...
   integer type with smallest rank for which sizeof(T) == sizeof(type)"),
   "with the same cv-qualifiers" */
Analysed<Type> TypeTransformationRules::with_signedness(Location at, Type type,
                                                        bool to_signed)
{
    struct Pair {
        FundamentalType signed_, unsigned_;
    };
    static constexpr std::array pairs{
        Pair{.signed_ = FundamentalType::SignedChar,
             .unsigned_ = FundamentalType::UnsignedChar},
        Pair{.signed_ = FundamentalType::ShortInt,
             .unsigned_ = FundamentalType::UnsignedShortInt},
        Pair{.signed_ = FundamentalType::Int,
             .unsigned_ = FundamentalType::UnsignedInt},
        Pair{.signed_ = FundamentalType::LongInt,
             .unsigned_ = FundamentalType::UnsignedLongInt},
        Pair{.signed_ = FundamentalType::LongLongInt,
             .unsigned_ = FundamentalType::UnsignedLongLongInt},
        Pair{.signed_ = FundamentalType::Int128,
             .unsigned_ = FundamentalType::UnsignedInt128},
    };
    const char *name = "make_unsigned";
    if (to_signed)
        name = "make_signed";
    /* (an enumeration's type is chosen by its underlying one) */
    Type represented = type;
    if (!type.as_array() && type.unqualified().is_enumeration())
        represented = Type::fundamental(type.unqualified().representation());
    /* [ext:clang_bit_int]: the type of the same width, but there is no
       signed one of a single bit */
    if (!type.as_array() && is_bit_int(represented.fundamental_type())) {
        unsigned width = bit_int_width(represented.fundamental_type());
        if (width == 1)
            return context.ill_formed(at, "meta.trans.sign",
                                      "'{}' is only compatible with "
                                      "non-_BitInt(1) integers and enum types, "
                                      "but was given '{}'",
                                      name, type);
        return Type::fundamental(bit_int_type(width, !to_signed))
            .qualified(type.qualifiers());
    }
    Optional<Pair> found;
    bool integral = !type.as_array() && represented.is_integral() &&
                    !(represented.unqualified() ==
                      Type::fundamental(FundamentalType::Bool));
    if (integral) {
        Type operand = type.unqualified();
        for (Pair pair : pairs)
            if (operand == Type::fundamental(pair.signed_) ||
                operand == Type::fundamental(pair.unsigned_))
                found = pair;
        auto layout = context.layout(operand);
        for (Pair pair : pairs)
            if (!found && layout &&
                context.layout(Type::fundamental(pair.signed_))->size ==
                    layout->size)
                found = pair;
    }
    if (!found && represented != type)
        return context.ill_formed(at, "meta.trans.sign",
                                  "'{}' is only compatible with non-bool "
                                  "integers and enum types, but was given "
                                  "'{}' whose underlying type is '{}'",
                                  name, type, represented);
    if (!found)
        return context.ill_formed(at, "meta.trans.sign",
                                  "'{}' is only compatible with non-bool "
                                  "integers and enum types, but was given "
                                  "'{}'",
                                  name, type);
    FundamentalType made = found->unsigned_;
    if (to_signed)
        made = found->signed_;
    return Type::fundamental(made).qualified(type.qualifiers());
}

void TypeTransformationRules::check_later(TypeTransformation which, Type type)
{
    Context::Obliged asked{.type = context.type_transformation(which, type),
                           .default_of = {}};
    if (context.collecting_obligations)
        context.obligations.append(asked);
    else if (context.saves_checks)
        context.saved_checks.append(asked);
}

Analysed<Type> TypeTransformationRules::transformed(Location at,
                                                    TypeTransformation which,
                                                    Type operand)
{
    if (operand.is_dependent())
        return context.type_transformation(which, operand);
    constexpr CvQualifiers cv{.const_ = true, .volatile_ = true};
    auto reference = operand.as_reference();
    Type referred = operand;
    if (reference)
        referred = reference->referred();
    /* [defns.referenceable]: "a function type that does not have
       cv-qualifiers or a ref-qualifier": of another there is no pointer or
       reference, and the type stays as it is */
    auto function = operand.as_function_type();
    bool referenceable = !function || !function->qualifiers().of_object();
    switch (which) {
    case TypeTransformation::RemoveCv:
        return without(operand, cv);
    case TypeTransformation::RemoveConst:
        return without(operand, {.const_ = true});
    case TypeTransformation::RemoveVolatile:
        return without(operand, {.volatile_ = true});
    case TypeTransformation::AliasNamed:
        return operand;
    case TypeTransformation::RemoveRestrict:
        return without(operand, {.restrict_ = true});
    case TypeTransformation::RemoveReference:
    case TypeTransformation::Typeof:
        return referred;
    case TypeTransformation::RemoveCvref:
        return without(referred, cv);
    case TypeTransformation::RemovePointer:
        if (!operand.as_array())
            if (auto pointer = operand.unqualified().as_pointer())
                return pointer->pointee();
        return operand;
    case TypeTransformation::RemoveExtent:
        if (auto array = operand.as_array())
            return array->element();
        return operand;
    case TypeTransformation::RemoveAllExtents: {
        return operand.element_type();
    }
    /* [meta.trans.ptr]: "If T names a referenceable type or a cv void
       type then the member typedef type names the same type as
       remove_reference_t<T>*" */
    case TypeTransformation::AddPointer:
        if (!referenceable)
            return operand;
        return context.pointer_to(referred);
    case TypeTransformation::AddLvalueReference:
        if (operand.is_void() || !referenceable)
            return operand;
        return context.reference_to(operand, true);
    case TypeTransformation::AddRvalueReference:
        if (operand.is_void() || !referenceable)
            return operand;
        return context.reference_to(operand, false);
    /* [meta.trans.other] decay: "Let U be remove_reference_t<T>.  If
       is_array_v<U> is true, the member typedef type equals
       remove_extent_t<U>*.  If is_function_v<U> is true, the member
       typedef type equals add_pointer_t<U>.  Otherwise the member typedef
       type equals remove_cv_t<U>." */
    case TypeTransformation::Decay:
        if (auto array = referred.as_array())
            return context.pointer_to(array->element());
        if (!referenceable)
            return operand;
        if (referred.as_function_type())
            return context.pointer_to(referred);
        return without(referred,
                       {.const_ = true, .volatile_ = true, .restrict_ = true});
    case TypeTransformation::MakeSigned:
        return with_signedness(at, operand, true);
    case TypeTransformation::MakeUnsigned:
        return with_signedness(at, operand, false);
    /* [meta.trans.other] underlying_type: "Mandates: T is not an
       incomplete enumeration type" */
    case TypeTransformation::UnderlyingType: {
        if (operand.as_array() || !operand.unqualified().is_enumeration())
            return context.ill_formed(at, "meta.trans.other",
                                      "only enumeration types have "
                                      "underlying types");
        FundamentalType underlying =
            operand.unqualified().as_enumeration()->underlying_type();
        if (underlying == FundamentalType::None)
            return context.ill_formed(at, "meta.trans.other",
                                      "cannot determine underlying type of "
                                      "incomplete enumeration type '{}'",
                                      operand);
        return Type::fundamental(underlying);
    }
    case TypeTransformation::Nonnull:
    case TypeTransformation::Nullable:
    case TypeTransformation::NullableResult:
    case TypeTransformation::NullUnspecified:
        if (takes_nullability(context, operand))
            return operand;
        return context.ill_formed(at, "ext:clang_nullability",
                                  "nullability specifier '{}' cannot be "
                                  "applied to non-pointer type '{}'",
                                  type_transformation_name(which), operand);
    case TypeTransformation::Restrict:
        if (reference || (!operand.as_array() && operand.as_pointer()))
            return operand;
        return context.ill_formed(at, "ext:gnu_restrict",
                                  "restrict requires a pointer or reference "
                                  "('{}' is invalid)",
                                  operand);
    }
    VBUG("a type transformation of no rule");
}

} // namespace cplusplus::sema2

} // extern "C++"
