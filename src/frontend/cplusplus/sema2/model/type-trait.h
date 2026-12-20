/*
 * type-trait.h: [ext:clang_type_traits] the traits the model answers
 * (doc/PLAN-sema2.md).
 */
#pragma once

#include <cstdint>

namespace cplusplus::sema2
{

/* [ext:clang_type_traits]: which trait a TypeTrait expression asks */
enum class TypeTraitKind : uint8_t {
    /* of a type's category ([meta.unary.cat], [meta.unary.comp],
       [meta.unary.prop]) */
    IsVoid,
    IsIntegral,
    IsFloatingPoint,
    IsArithmetic,
    IsArray,
    IsBoundedArray,
    IsUnboundedArray,
    IsPointer,
    IsLvalueReference,
    IsRvalueReference,
    IsReference,
    IsFunction,
    IsEnum,
    IsScopedEnum,
    IsClass,
    IsUnion,
    IsMemberPointer,
    IsMemberFunctionPointer,
    IsMemberObjectPointer,
    IsFundamental,
    IsScalar,
    IsCompound,
    IsObject,
    IsConst,
    IsVolatile,
    IsSigned,
    IsUnsigned,
    ArrayRank,
    /* of a class's properties ([class.prop], [basic.types]) */
    IsTrivial,
    IsTriviallyCopyable,
    IsTriviallyDestructible,
    IsStandardLayout,
    IsPod,
    IsLiteral,
    IsAggregate,
    IsEmpty,
    IsPolymorphic,
    IsAbstract,
    IsFinal,
    HasVirtualDestructor,
    IsDestructible,
    IsNothrowDestructible,
    /* [meta.rel] */
    IsSame,
};

} // namespace cplusplus::sema2
