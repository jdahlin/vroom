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

/* the floating-point types whose values the model has no form of yet
   (long double: x87's; [ext:clang_float16] _Float16 and __bf16: VIR has
   no 16-bit scalar): what a refusal of a conversion of one, or of an
   operator on one, says; none for another type */
struct UnmodelledFloating {
    const char *conversion;
    const char *operation;
};
Optional<UnmodelledFloating> unmodelled_floating(FundamentalType type);

/* [conv.qual]/3: whether a prvalue of the pointer type `from` converts to
   the pointer type `to` by a qualification conversion (or is the same
   type); none through an array level, which the model does not compare
   yet */
Optional<bool> qualification_convertible(Type from, Type to);

class ConversionRules
{
  public:
    explicit ConversionRules(Context &context) : context(context)
    {
    }
    /* [conv.prom]/1-/6: the type an integral type promotes to: itself
       when no integral promotion applies */
    FundamentalType promoted(FundamentalType type) const;
    /* [conv]/1: the prvalue `value` of an arithmetic type converted to
       the arithmetic type `destination` (cv-unqualified) by the one
       standard conversion of the third group that applies; a pointer
       prvalue to bool too ([conv.bool]); none when no standard conversion
       converts it (the caller says what was being initialized) */
    /* the standard conversion `arithmetic` would make, built by none:
       Identity of the same type, none when there is no such conversion */
    Analysed<Optional<ConversionKind>> arithmetic_kind(Expression value,
                                                       Type destination);
    Analysed<Optional<Expression>> arithmetic(Expression value,
                                              Type destination);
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
    /* [conv.prom]/3, /4: a prvalue of unscoped enumeration type
       converted to the type it promotes to; another prvalue as it is */
    Expression promote_enumeration(Expression prvalue);
    /* `prvalue` of integral type converted to the integral type `to` */
    Expression integral(Expression prvalue, FundamentalType to);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
