/*
 * standard-conversions.h: the rules of [conv] Standard conversions
 * (doc/PLAN-sema2.md): the integral promotions and conversions, the
 * boolean conversion, the ranks they are decided by, and [expr.arith.conv]
 * the usual arithmetic conversions (arithmetic-conversions.cpp).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [conv.rank]/1: the integer conversion rank of an integral type: a
   higher rank is a greater number; the signed and unsigned types of one
   width share theirs (/1.6) */
unsigned integer_rank(FundamentalType type);

/* [conv.qual]/3: whether a prvalue of the pointer type `from` converts to
   the pointer type `to` by a qualification conversion (or is the same
   type); none through an array level of a variable or dependent bound */
Optional<bool> qualification_convertible(Type from, Type to);

/* [over.ics.scs]/3: "Each conversion in Table 17 also has an associated
   rank (Exact Match, Promotion, or Conversion)" */
enum class ConversionRank : uint8_t {
    ExactMatch,
    Promotion,
    Conversion,
    /* [impl.clang]: between a real and a complex value, worse than a
       conversion */
    ComplexReal,
    /* [impl.clang]: a scalar to an extended vector, worse than any
       conversion to a scalar */
    VectorSplat,
};

/* [over.ics.scs] Table 17: a conversion's rank, the one table overload
   resolution reads */
constexpr ConversionRank conversion_rank(ConversionKind kind)
{
    switch (kind) {
    case ConversionKind::Identity:
    case ConversionKind::ArrayToPointer:
    case ConversionKind::BackingArray:
    case ConversionKind::FunctionToPointer:
    case ConversionKind::Qualification:
    case ConversionKind::FunctionPointer:
    case ConversionKind::ToAtomic:
        return ConversionRank::ExactMatch;
    case ConversionKind::IntegralPromotion:
    case ConversionKind::FloatingPromotion:
    case ConversionKind::ComplexPromotion:
        return ConversionRank::Promotion;
    case ConversionKind::NullPointer:
    case ConversionKind::PointerToVoid:
    case ConversionKind::Integral:
    case ConversionKind::Boolean:
    case ConversionKind::FloatingConversion:
    case ConversionKind::FloatingIntegral:
    case ConversionKind::ToVoid:
    case ConversionKind::DerivedToBase:
    case ConversionKind::DerivedToDirectBase:
    /* (casts' alone, never ranked) */
    case ConversionKind::BaseToDerived:
    case ConversionKind::Pointer:
    case ConversionKind::PointerFromVoid:
    case ConversionKind::IntegralToPointer:
    case ConversionKind::PointerToIntegral:
    case ConversionKind::MemberOfBase:
    case ConversionKind::MemberOfDerived:
    case ConversionKind::VectorBits:
    case ConversionKind::ComplexConversion:
        return ConversionRank::Conversion;
    case ConversionKind::RealToComplex:
    case ConversionKind::ComplexToReal:
        return ConversionRank::ComplexReal;
    case ConversionKind::VectorSplat:
        return ConversionRank::VectorSplat;
    }
    return ConversionRank::Conversion;
}

/* a standard conversion as classified once: the operation initialization
   applies (and lowering emits), its rank, and what [over.ics.rank] breaks
   ties of equal rank by */
struct StandardConversion {
    ConversionKind operation = ConversionKind::Identity;
    ConversionRank rank = ConversionRank::ExactMatch;
    /* [conv.prom]/4: an unscoped enumeration whose underlying type is
       fixed, promoted to that type ([over.ics.rank]/4.2) */
    bool to_fixed_underlying = false;
    /* [conv.ptr]/2's conversion to cv void* with cv-qualifiers added
       after it ([over.ics.rank]/3.2.1) */
    bool qualification_after = false;
    /* [conv.bool] of a pointer or a pointer to member
       ([over.ics.rank]/4.1) */
    bool pointer_to_bool = false;
    /* [impl.clang] a vector_size vector and an ext_vector_type of the same
       lanes, better than another conversion of vectors */
    bool compatible_vectors = false;
    /* [impl.clang] [diff.lex]: a string literal to a pointer to its
       character type without const, which makes a function that needs it
       worse than any that does not (OverloadResolution::better) */
    bool writable_string = false;
    /* [impl.clang] to _Atomic(T): `operation` is the conversion to T, then
       the value is made atomic */
    bool to_atomic = false;
};

class ConversionRules
{
  public:
    explicit ConversionRules(Context &context) : context(context)
    {
    }
    /* [conv.prom]/1-/6: the type an integral type promotes to: itself
       when no integral promotion applies */
    FundamentalType promoted(FundamentalType type) const;
    /* ... of the integral prvalue `prvalue`, a bit-field's value by
       [conv.prom]/5 */
    FundamentalType promoted(Expression prvalue) const;
    /* [conv]/1: the prvalue `value` of an arithmetic type converted to
       the arithmetic type `destination` (cv-unqualified) by the one
       standard conversion of the third group that applies; a pointer
       prvalue to bool too ([conv.bool]); none when no standard conversion
       converts it (the caller says what was being initialized) */
    /* the standard conversion `arithmetic` would make, classified and
       built by none: Identity of the same type, none when there is no
       such conversion.  Initialization, casts and overload resolution all
       ask this one classification */
    Analysed<Optional<StandardConversion>> classify(Expression value,
                                                    Type destination);
    /* [conv.ptr], [conv.qual], [conv.fctptr]: `value` (of type `source`,
       a pointer after the lvalue transformations, or a null pointer
       constant) to the pointer type `destination`, classified once for
       initialization and overload resolution; none when no standard
       conversion converts it */
    Analysed<Optional<StandardConversion>>
    classify_pointer(Expression value, Type source, Type destination);
    /* [conv.mem], [conv.qual], [conv.fctptr]: the same to the
       pointer-to-member type `destination` */
    Analysed<Optional<StandardConversion>>
    classify_member_pointer(Expression value, Type source, Type destination);
    Analysed<Optional<Expression>> arithmetic(Expression value,
                                              Type destination);
    /* [over.ics.scs]/1, [conv]/1: the standard conversion sequence that
       converts `value` (as written: the lvalue transformations,
       [conv.lval], [conv.array], [conv.func], are its first step) to the
       non-class, non-reference type `destination`, classified once: what
       overload resolution ranks and initialization applies; none when
       no standard conversion sequence converts it */
    Analysed<Optional<StandardConversion>> sequence(Expression value,
                                                    Type destination);
    /* the conversion `classified` applied to `prvalue` (the value after
       the lvalue transformations), to the cv-unqualified `destination` */
    Analysed<Expression> apply(Expression prvalue, Type destination,
                               StandardConversion classified);
    /* [ext:gnu_vector_size], [ext:clang_ext_vector_type]: the conversion
       between two different types, one a vector */
    Optional<StandardConversion> vector_sequence(Type from, Type destination);
    /* [expr.call]/12: an argument passed through an ellipsis after the
       lvalue-to-rvalue, array-to-pointer and function-to-pointer
       conversions: "If the argument has integral or enumeration type that
       is subject to the integral promotions ([conv.prom]), or a
       floating-point type that is subject to the floating-point promotion
       ([conv.fpprom]), the value of the argument is converted to the
       promoted type before the call" (the integral promotion here) */
    Analysed<Expression> promote(Expression prvalue);
    /* [expr.arith.conv]/1: the usual arithmetic conversions of two
       prvalues of arithmetic type, each replaced by its conversion to the
       common type, which is the answer */
    Analysed<Type> usual_arithmetic(Expression &left, Expression &right);
    Analysed<Type> complex_arithmetic(Expression &left, Expression &right);
    FundamentalType common_integral(FundamentalType x, FundamentalType y) const;
    /* [conv.prom]/3, /4: a prvalue of unscoped enumeration type
       converted to the type it promotes to; another prvalue as it is */
    Expression promote_enumeration(Expression prvalue);
    /* [ext:clang_float16]: an __fp16 converted to float, as any arithmetic
       on it is; another prvalue as it is */
    Expression promote_half(Expression prvalue);
    /* `prvalue` of integral type converted to the integral type `to` */
    Expression integral(Expression prvalue, FundamentalType to);
    /* [ext:gnu_complex]: the conversion between `source` and `destination`,
       one of them complex */
    Optional<ConversionKind> complex_kind(Type source, Type destination) const;
    /* [ext:gnu_complex]: a prvalue of real type as the real part of the
       complex type `to`, or converted to another complex type */
    Analysed<Expression> to_complex(Expression prvalue, Type to);

  private:
    Analysed<Optional<ConversionKind>> arithmetic_kind(Expression value,
                                                       Type destination);
    Context &context;
};

} // namespace cplusplus::sema2
