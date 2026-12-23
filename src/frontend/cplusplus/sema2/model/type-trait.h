/*
 * type-trait.h: [ext:clang_type_traits] the traits the model answers
 * (doc/PLAN-sema2.md).
 */
#pragma once

#include <array>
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
    /* clang's deprecated GNU traits of special members, and
       has_unique_object_representations */
    HasTrivialConstructor,
    HasTrivialDestructor,
    HasTrivialCopy,
    HasTrivialAssign,
    HasTrivialMoveConstructor,
    HasTrivialMoveAssign,
    HasNothrowConstructor,
    HasNothrowCopy,
    HasNothrowAssign,
    HasNothrowMoveAssign,
    HasUniqueObjectRepresentations,
    /* [ext:clang_type_traits]: of relocation, comparison and lifetime */
    IsTriviallyRelocatable,
    IsCppTriviallyRelocatable,
    IsTriviallyEqualityComparable,
    IsCompleteType,
    IsImplicitLifetime,
    IsBitwiseCloneable,
    CanPassInRegs,
    /* (its value-dependent form: the others are literals) */
    ArrayExtent,
    /* [meta.unary.prop]: of an initialization or assignment */
    IsConstructible,
    IsTriviallyConstructible,
    IsNothrowConstructible,
    IsAssignable,
    IsTriviallyAssignable,
    IsNothrowAssignable,
    ReferenceConstructsFromTemporary,
    ReferenceConvertsFromTemporary,
    /* [meta.rel] */
    IsBaseOf,
    IsConvertible,
    IsNothrowConvertible,
    IsLayoutCompatible,
    IsPointerInterconvertibleBaseOf,
    IsVirtualBaseOf,
    LtSynthesizesFromSpaceship,
    LeSynthesizesFromSpaceship,
    GtSynthesizesFromSpaceship,
    GeSynthesizesFromSpaceship,
    IsSame,
    /* [meta.const.eval]: __builtin_is_constant_evaluated, of no type */
    IsConstantEvaluated,
};

/* [impl.clang] how many types a trait takes (at least `arity`, more when
   `variadic`), and whether it relates them (type-relations.cpp) */
struct TraitShape {
    uint8_t arity = 1;
    bool variadic = false;
    bool related = false;
};
constexpr TraitShape trait_shape(TypeTraitKind trait)
{
    switch (trait) {
    case TypeTraitKind::IsConstructible:
    case TypeTraitKind::IsTriviallyConstructible:
    case TypeTraitKind::IsNothrowConstructible:
        return {.arity = 1, .variadic = true, .related = true};
    case TypeTraitKind::IsAssignable:
    case TypeTraitKind::IsTriviallyAssignable:
    case TypeTraitKind::IsNothrowAssignable:
    case TypeTraitKind::IsBaseOf:
    case TypeTraitKind::IsConvertible:
    case TypeTraitKind::IsNothrowConvertible:
    case TypeTraitKind::IsLayoutCompatible:
    case TypeTraitKind::IsPointerInterconvertibleBaseOf:
    case TypeTraitKind::ReferenceConstructsFromTemporary:
    case TypeTraitKind::ReferenceConvertsFromTemporary:
    case TypeTraitKind::IsVirtualBaseOf:
    case TypeTraitKind::LtSynthesizesFromSpaceship:
    case TypeTraitKind::LeSynthesizesFromSpaceship:
    case TypeTraitKind::GtSynthesizesFromSpaceship:
    case TypeTraitKind::GeSynthesizesFromSpaceship:
        return {.arity = 2, .related = true};
    case TypeTraitKind::IsSame:
        return {.arity = 2};
    default:
        return {};
    }
}

/* the keywords: clang's spellings of each trait (the first, the one its
   printer gives) */
struct TraitSpelling {
    const char *name;
    TypeTraitKind trait;
};
inline constexpr std::array type_trait_names = {
    TraitSpelling{.name = "__is_void", .trait = TypeTraitKind::IsVoid},
    TraitSpelling{.name = "__is_integral", .trait = TypeTraitKind::IsIntegral},
    TraitSpelling{.name = "__is_floating_point",
                  .trait = TypeTraitKind::IsFloatingPoint},
    TraitSpelling{.name = "__is_arithmetic",
                  .trait = TypeTraitKind::IsArithmetic},
    TraitSpelling{.name = "__is_array", .trait = TypeTraitKind::IsArray},
    TraitSpelling{.name = "__is_bounded_array",
                  .trait = TypeTraitKind::IsBoundedArray},
    TraitSpelling{.name = "__is_unbounded_array",
                  .trait = TypeTraitKind::IsUnboundedArray},
    TraitSpelling{.name = "__is_pointer", .trait = TypeTraitKind::IsPointer},
    TraitSpelling{.name = "__is_lvalue_reference",
                  .trait = TypeTraitKind::IsLvalueReference},
    TraitSpelling{.name = "__is_rvalue_reference",
                  .trait = TypeTraitKind::IsRvalueReference},
    TraitSpelling{.name = "__is_reference",
                  .trait = TypeTraitKind::IsReference},
    TraitSpelling{.name = "__is_function", .trait = TypeTraitKind::IsFunction},
    TraitSpelling{.name = "__is_enum", .trait = TypeTraitKind::IsEnum},
    TraitSpelling{.name = "__is_scoped_enum",
                  .trait = TypeTraitKind::IsScopedEnum},
    TraitSpelling{.name = "__is_class", .trait = TypeTraitKind::IsClass},
    TraitSpelling{.name = "__is_union", .trait = TypeTraitKind::IsUnion},
    TraitSpelling{.name = "__is_member_pointer",
                  .trait = TypeTraitKind::IsMemberPointer},
    TraitSpelling{.name = "__is_member_function_pointer",
                  .trait = TypeTraitKind::IsMemberFunctionPointer},
    TraitSpelling{.name = "__is_member_object_pointer",
                  .trait = TypeTraitKind::IsMemberObjectPointer},
    TraitSpelling{.name = "__is_fundamental",
                  .trait = TypeTraitKind::IsFundamental},
    TraitSpelling{.name = "__is_scalar", .trait = TypeTraitKind::IsScalar},
    TraitSpelling{.name = "__is_compound", .trait = TypeTraitKind::IsCompound},
    TraitSpelling{.name = "__is_object", .trait = TypeTraitKind::IsObject},
    TraitSpelling{.name = "__is_const", .trait = TypeTraitKind::IsConst},
    TraitSpelling{.name = "__is_volatile", .trait = TypeTraitKind::IsVolatile},
    TraitSpelling{.name = "__is_signed", .trait = TypeTraitKind::IsSigned},
    TraitSpelling{.name = "__is_unsigned", .trait = TypeTraitKind::IsUnsigned},
    TraitSpelling{.name = "__array_rank", .trait = TypeTraitKind::ArrayRank},
    TraitSpelling{.name = "__is_trivial", .trait = TypeTraitKind::IsTrivial},
    TraitSpelling{.name = "__is_trivially_copyable",
                  .trait = TypeTraitKind::IsTriviallyCopyable},
    TraitSpelling{.name = "__is_trivially_destructible",
                  .trait = TypeTraitKind::IsTriviallyDestructible},
    TraitSpelling{.name = "__is_standard_layout",
                  .trait = TypeTraitKind::IsStandardLayout},
    TraitSpelling{.name = "__is_pod", .trait = TypeTraitKind::IsPod},
    TraitSpelling{.name = "__is_literal", .trait = TypeTraitKind::IsLiteral},
    /* (clang's other spellings of a trait) */
    TraitSpelling{.name = "__is_literal_type",
                  .trait = TypeTraitKind::IsLiteral},
    TraitSpelling{.name = "__is_aggregate",
                  .trait = TypeTraitKind::IsAggregate},
    TraitSpelling{.name = "__is_empty", .trait = TypeTraitKind::IsEmpty},
    TraitSpelling{.name = "__is_polymorphic",
                  .trait = TypeTraitKind::IsPolymorphic},
    TraitSpelling{.name = "__is_abstract", .trait = TypeTraitKind::IsAbstract},
    TraitSpelling{.name = "__is_final", .trait = TypeTraitKind::IsFinal},
    TraitSpelling{.name = "__has_virtual_destructor",
                  .trait = TypeTraitKind::HasVirtualDestructor},
    TraitSpelling{.name = "__is_destructible",
                  .trait = TypeTraitKind::IsDestructible},
    TraitSpelling{.name = "__is_nothrow_destructible",
                  .trait = TypeTraitKind::IsNothrowDestructible},
    TraitSpelling{.name = "__has_trivial_constructor",
                  .trait = TypeTraitKind::HasTrivialConstructor},
    TraitSpelling{.name = "__has_trivial_destructor",
                  .trait = TypeTraitKind::HasTrivialDestructor},
    TraitSpelling{.name = "__has_unique_object_representations",
                  .trait = TypeTraitKind::HasUniqueObjectRepresentations},
    TraitSpelling{.name = "__reference_constructs_from_temporary",
                  .trait = TypeTraitKind::ReferenceConstructsFromTemporary},
    TraitSpelling{.name = "__reference_converts_from_temporary",
                  .trait = TypeTraitKind::ReferenceConvertsFromTemporary},
    TraitSpelling{.name = "__is_constructible",
                  .trait = TypeTraitKind::IsConstructible},
    TraitSpelling{.name = "__is_trivially_constructible",
                  .trait = TypeTraitKind::IsTriviallyConstructible},
    TraitSpelling{.name = "__is_nothrow_constructible",
                  .trait = TypeTraitKind::IsNothrowConstructible},
    TraitSpelling{.name = "__is_assignable",
                  .trait = TypeTraitKind::IsAssignable},
    TraitSpelling{.name = "__is_trivially_assignable",
                  .trait = TypeTraitKind::IsTriviallyAssignable},
    TraitSpelling{.name = "__is_nothrow_assignable",
                  .trait = TypeTraitKind::IsNothrowAssignable},
    TraitSpelling{.name = "__is_base_of", .trait = TypeTraitKind::IsBaseOf},
    TraitSpelling{.name = "__is_convertible",
                  .trait = TypeTraitKind::IsConvertible},
    TraitSpelling{.name = "__is_nothrow_convertible",
                  .trait = TypeTraitKind::IsNothrowConvertible},
    TraitSpelling{.name = "__is_layout_compatible",
                  .trait = TypeTraitKind::IsLayoutCompatible},
    TraitSpelling{.name = "__is_pointer_interconvertible_base_of",
                  .trait = TypeTraitKind::IsPointerInterconvertibleBaseOf},
    TraitSpelling{.name = "__is_convertible_to",
                  .trait = TypeTraitKind::IsConvertible},
    TraitSpelling{.name = "__is_same", .trait = TypeTraitKind::IsSame},
    TraitSpelling{.name = "__is_same_as", .trait = TypeTraitKind::IsSame},
    TraitSpelling{.name = "__has_trivial_copy",
                  .trait = TypeTraitKind::HasTrivialCopy},
    TraitSpelling{.name = "__has_trivial_assign",
                  .trait = TypeTraitKind::HasTrivialAssign},
    TraitSpelling{.name = "__has_trivial_move_constructor",
                  .trait = TypeTraitKind::HasTrivialMoveConstructor},
    TraitSpelling{.name = "__has_trivial_move_assign",
                  .trait = TypeTraitKind::HasTrivialMoveAssign},
    TraitSpelling{.name = "__has_nothrow_constructor",
                  .trait = TypeTraitKind::HasNothrowConstructor},
    TraitSpelling{.name = "__has_nothrow_copy",
                  .trait = TypeTraitKind::HasNothrowCopy},
    TraitSpelling{.name = "__has_nothrow_assign",
                  .trait = TypeTraitKind::HasNothrowAssign},
    TraitSpelling{.name = "__has_nothrow_move_assign",
                  .trait = TypeTraitKind::HasNothrowMoveAssign},
    TraitSpelling{.name = "__is_trivially_relocatable",
                  .trait = TypeTraitKind::IsTriviallyRelocatable},
    TraitSpelling{.name = "__builtin_is_cpp_trivially_relocatable",
                  .trait = TypeTraitKind::IsCppTriviallyRelocatable},
    TraitSpelling{.name = "__is_trivially_equality_comparable",
                  .trait = TypeTraitKind::IsTriviallyEqualityComparable},
    TraitSpelling{.name = "__is_complete_type",
                  .trait = TypeTraitKind::IsCompleteType},
    TraitSpelling{.name = "__builtin_is_implicit_lifetime",
                  .trait = TypeTraitKind::IsImplicitLifetime},
    TraitSpelling{.name = "__is_bitwise_cloneable",
                  .trait = TypeTraitKind::IsBitwiseCloneable},
    TraitSpelling{.name = "__can_pass_in_regs",
                  .trait = TypeTraitKind::CanPassInRegs},
    TraitSpelling{.name = "__builtin_is_virtual_base_of",
                  .trait = TypeTraitKind::IsVirtualBaseOf},
    TraitSpelling{.name = "__builtin_lt_synthesizes_from_spaceship",
                  .trait = TypeTraitKind::LtSynthesizesFromSpaceship},
    TraitSpelling{.name = "__builtin_le_synthesizes_from_spaceship",
                  .trait = TypeTraitKind::LeSynthesizesFromSpaceship},
    TraitSpelling{.name = "__builtin_gt_synthesizes_from_spaceship",
                  .trait = TypeTraitKind::GtSynthesizesFromSpaceship},
    TraitSpelling{.name = "__builtin_ge_synthesizes_from_spaceship",
                  .trait = TypeTraitKind::GeSynthesizesFromSpaceship},
    TraitSpelling{.name = "__reference_binds_to_temporary",
                  .trait = TypeTraitKind::ReferenceConstructsFromTemporary},
    TraitSpelling{.name = "__is_sealed", .trait = TypeTraitKind::IsFinal},
    TraitSpelling{.name = "__array_extent",
                  .trait = TypeTraitKind::ArrayExtent},
};

/* clang's spelling of a trait, the one its printer gives */
constexpr const char *type_trait_keyword(TypeTraitKind trait)
{
    for (const TraitSpelling &k : type_trait_names)
        if (k.trait == trait)
            return k.name;
    return "";
}

} // namespace cplusplus::sema2
