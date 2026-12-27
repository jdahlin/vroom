/*
 * type-trait.h: [ext:clang_type_traits] the traits the model answers
 * (doc/PLAN-sema2.md).
 */
#pragma once

#include <array>
#include <cstddef>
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
    /* the lanes of a vector type */
    VectorElements,
    /* [dcl.struct.bind]: how many names a structured binding of the type
       has */
    StructuredBindingSize,
    /* [meta.const.eval]: __builtin_is_constant_evaluated, of no type */
    IsConstantEvaluated,
    Count, /* no trait: how many there are */
};

/* [basic.types]/1: "A class that has been declared but not defined ... is
   an incompletely-defined object type"; [impl.clang] which traits require
   a complete class (clang's "incomplete type 'T' used in type trait
   expression"): an array's element, except where an array of unknown bound
   is answered without it, or the type itself */
enum class Completeness : uint8_t {
    None,
    Element,
    BoundedElement,
    Itself,
};

/* what answers a trait: `answer` (type-traits.cpp) of one type,
   type_relation (type-relations.cpp) or class_query (class-traits.cpp) */
enum class TraitAnswer : uint8_t { OneType, Relation, ClassQuery };

/* [impl.clang] a trait: how many types it takes (at least `arity`, more
   when `variadic`), what it needs complete and what answers it */
struct TraitRow {
    TypeTraitKind kind{};
    /* clang's spelling, the one its printer gives */
    const char *name = "";
    uint8_t arity = 1;
    bool variadic = false;
    Completeness completeness = Completeness::None;
    TraitAnswer answer = TraitAnswer::OneType;
};

consteval auto trait_rows()
{
    using enum TypeTraitKind;
    using enum Completeness;
    using enum TraitAnswer;
    return std::array{
        TraitRow{.kind = IsVoid, .name = "__is_void"},
        TraitRow{.kind = IsIntegral, .name = "__is_integral"},
        TraitRow{.kind = IsFloatingPoint, .name = "__is_floating_point"},
        TraitRow{.kind = IsArithmetic, .name = "__is_arithmetic"},
        TraitRow{.kind = IsArray, .name = "__is_array"},
        TraitRow{.kind = IsBoundedArray, .name = "__is_bounded_array"},
        TraitRow{.kind = IsUnboundedArray, .name = "__is_unbounded_array"},
        TraitRow{.kind = IsPointer, .name = "__is_pointer"},
        TraitRow{.kind = IsLvalueReference, .name = "__is_lvalue_reference"},
        TraitRow{.kind = IsRvalueReference, .name = "__is_rvalue_reference"},
        TraitRow{.kind = IsReference, .name = "__is_reference"},
        TraitRow{.kind = IsFunction, .name = "__is_function"},
        TraitRow{.kind = IsEnum, .name = "__is_enum"},
        TraitRow{.kind = IsScopedEnum, .name = "__is_scoped_enum"},
        TraitRow{.kind = IsClass, .name = "__is_class"},
        TraitRow{.kind = IsUnion, .name = "__is_union"},
        TraitRow{.kind = IsMemberPointer, .name = "__is_member_pointer"},
        TraitRow{.kind = IsMemberFunctionPointer,
                 .name = "__is_member_function_pointer"},
        TraitRow{.kind = IsMemberObjectPointer,
                 .name = "__is_member_object_pointer"},
        TraitRow{.kind = IsFundamental, .name = "__is_fundamental"},
        TraitRow{.kind = IsScalar, .name = "__is_scalar"},
        TraitRow{.kind = IsCompound, .name = "__is_compound"},
        TraitRow{.kind = IsObject, .name = "__is_object"},
        TraitRow{.kind = IsConst, .name = "__is_const"},
        TraitRow{.kind = IsVolatile, .name = "__is_volatile"},
        TraitRow{.kind = IsSigned, .name = "__is_signed"},
        TraitRow{.kind = IsUnsigned, .name = "__is_unsigned"},
        TraitRow{.kind = ArrayRank, .name = "__array_rank"},
        TraitRow{
            .kind = IsTrivial, .name = "__is_trivial", .completeness = Element},
        TraitRow{.kind = IsTriviallyCopyable,
                 .name = "__is_trivially_copyable",
                 .completeness = Element},
        TraitRow{.kind = IsTriviallyDestructible,
                 .name = "__is_trivially_destructible",
                 .completeness = BoundedElement},
        TraitRow{.kind = IsStandardLayout,
                 .name = "__is_standard_layout",
                 .completeness = Element},
        TraitRow{.kind = IsPod, .name = "__is_pod", .completeness = Element},
        TraitRow{
            .kind = IsLiteral, .name = "__is_literal", .completeness = Element},
        TraitRow{.kind = IsAggregate,
                 .name = "__is_aggregate",
                 .completeness = Itself},
        TraitRow{.kind = IsEmpty, .name = "__is_empty", .completeness = Itself},
        TraitRow{.kind = IsPolymorphic,
                 .name = "__is_polymorphic",
                 .completeness = Itself},
        TraitRow{.kind = IsAbstract,
                 .name = "__is_abstract",
                 .completeness = Itself},
        TraitRow{.kind = IsFinal, .name = "__is_final", .completeness = Itself},
        TraitRow{.kind = HasVirtualDestructor,
                 .name = "__has_virtual_destructor",
                 .completeness = Element},
        TraitRow{.kind = IsDestructible,
                 .name = "__is_destructible",
                 .completeness = BoundedElement},
        TraitRow{.kind = IsNothrowDestructible,
                 .name = "__is_nothrow_destructible",
                 .completeness = BoundedElement},
        TraitRow{.kind = HasTrivialConstructor,
                 .name = "__has_trivial_constructor",
                 .completeness = Element},
        TraitRow{.kind = HasTrivialDestructor,
                 .name = "__has_trivial_destructor",
                 .completeness = Element},
        TraitRow{.kind = HasTrivialCopy,
                 .name = "__has_trivial_copy",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasTrivialAssign,
                 .name = "__has_trivial_assign",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasTrivialMoveConstructor,
                 .name = "__has_trivial_move_constructor",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasTrivialMoveAssign,
                 .name = "__has_trivial_move_assign",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasNothrowConstructor,
                 .name = "__has_nothrow_constructor",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasNothrowCopy,
                 .name = "__has_nothrow_copy",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasNothrowAssign,
                 .name = "__has_nothrow_assign",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasNothrowMoveAssign,
                 .name = "__has_nothrow_move_assign",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = HasUniqueObjectRepresentations,
                 .name = "__has_unique_object_representations",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = IsTriviallyRelocatable,
                 .name = "__is_trivially_relocatable",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = IsCppTriviallyRelocatable,
                 .name = "__builtin_is_cpp_trivially_relocatable",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = IsTriviallyEqualityComparable,
                 .name = "__is_trivially_equality_comparable",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = IsCompleteType,
                 .name = "__is_complete_type",
                 .answer = ClassQuery},
        TraitRow{.kind = IsImplicitLifetime,
                 .name = "__builtin_is_implicit_lifetime",
                 .completeness = Itself,
                 .answer = ClassQuery},
        TraitRow{.kind = IsBitwiseCloneable,
                 .name = "__is_bitwise_cloneable",
                 .completeness = Element,
                 .answer = ClassQuery},
        TraitRow{.kind = CanPassInRegs,
                 .name = "__can_pass_in_regs",
                 .completeness = Itself,
                 .answer = ClassQuery},
        TraitRow{.kind = ArrayExtent, .name = "__array_extent"},
        TraitRow{.kind = IsConstructible,
                 .name = "__is_constructible",
                 .variadic = true,
                 .answer = Relation},
        TraitRow{.kind = IsTriviallyConstructible,
                 .name = "__is_trivially_constructible",
                 .variadic = true,
                 .answer = Relation},
        TraitRow{.kind = IsNothrowConstructible,
                 .name = "__is_nothrow_constructible",
                 .variadic = true,
                 .answer = Relation},
        TraitRow{.kind = IsAssignable,
                 .name = "__is_assignable",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsTriviallyAssignable,
                 .name = "__is_trivially_assignable",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsNothrowAssignable,
                 .name = "__is_nothrow_assignable",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = ReferenceConstructsFromTemporary,
                 .name = "__reference_constructs_from_temporary",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = ReferenceConvertsFromTemporary,
                 .name = "__reference_converts_from_temporary",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsBaseOf,
                 .name = "__is_base_of",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsConvertible,
                 .name = "__is_convertible",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsNothrowConvertible,
                 .name = "__is_nothrow_convertible",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsLayoutCompatible,
                 .name = "__is_layout_compatible",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsPointerInterconvertibleBaseOf,
                 .name = "__is_pointer_interconvertible_base_of",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsVirtualBaseOf,
                 .name = "__builtin_is_virtual_base_of",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = LtSynthesizesFromSpaceship,
                 .name = "__builtin_lt_synthesizes_from_spaceship",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = LeSynthesizesFromSpaceship,
                 .name = "__builtin_le_synthesizes_from_spaceship",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = GtSynthesizesFromSpaceship,
                 .name = "__builtin_gt_synthesizes_from_spaceship",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = GeSynthesizesFromSpaceship,
                 .name = "__builtin_ge_synthesizes_from_spaceship",
                 .arity = 2,
                 .answer = Relation},
        TraitRow{.kind = IsSame, .name = "__is_same", .arity = 2},
        TraitRow{.kind = VectorElements, .name = "__builtin_vectorelements"},
        TraitRow{.kind = StructuredBindingSize,
                 .name = "__builtin_structured_binding_size"},
        TraitRow{.kind = IsConstantEvaluated},
    };
}
inline constexpr std::array type_traits = trait_rows();

consteval bool every_trait_has_its_row()
{
    size_t at = 0;
    for (const TraitRow &row : type_traits)
        if (static_cast<size_t>(row.kind) != at++)
            return false;
    return at == static_cast<size_t>(TypeTraitKind::Count);
}
static_assert(every_trait_has_its_row());

constexpr const TraitRow &trait_row(TypeTraitKind trait)
{
    return type_traits[static_cast<size_t>(trait)];
}

/* the other keywords clang spells some traits by */
struct TraitSpelling {
    const char *name;
    TypeTraitKind trait;
};
inline constexpr std::array type_trait_aliases = {
    TraitSpelling{.name = "__is_literal_type",
                  .trait = TypeTraitKind::IsLiteral},
    TraitSpelling{.name = "__is_convertible_to",
                  .trait = TypeTraitKind::IsConvertible},
    TraitSpelling{.name = "__is_same_as", .trait = TypeTraitKind::IsSame},
    TraitSpelling{.name = "__reference_binds_to_temporary",
                  .trait = TypeTraitKind::ReferenceConstructsFromTemporary},
    TraitSpelling{.name = "__is_sealed", .trait = TypeTraitKind::IsFinal},
};

} // namespace cplusplus::sema2
