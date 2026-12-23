/*
 * arithmetic-conversions.cpp: [expr.arith.conv] Usual arithmetic
 * conversions, of integral, floating-point and unscoped enumeration
 * operands (the model has no long double values yet).
 */
#include "standard-conversions.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

/* [basic.fundamental]/2: "For each of the standard signed integer types,
   there exists a corresponding (but different) standard unsigned integer
   type" (and of __int128, [ext:gnu_int128]) */
static FundamentalType corresponding_unsigned(FundamentalType type)
{
    if (is_bit_int(type))
        return bit_int_type(bit_int_width(type), true);
    switch (type) {
    case FundamentalType::LongInt:
        return FundamentalType::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return FundamentalType::UnsignedLongLongInt;
    case FundamentalType::Int128:
        return FundamentalType::UnsignedInt128;
    default:
        return FundamentalType::UnsignedInt;
    }
}

/* `prvalue` converted to the integral type `to`: the integral promotion
   when that is what it is, else the integral conversion */
Expression ConversionRules::integral(Expression prvalue, FundamentalType to)
{
    FundamentalType from = prvalue.type().unqualified().representation();
    if (from == to)
        return prvalue;
    ConversionKind kind = ConversionKind::Integral;
    if (promoted(from) == to)
        kind = ConversionKind::IntegralPromotion;
    return new (context)
        ConversionExpression(prvalue, Type::fundamental(to), kind);
}

/* [expr.arith.conv]/1: "Many binary operators that expect operands of
   arithmetic or enumeration type cause conversions and yield result types
   in a similar way.  The purpose is to yield a common type, which is also
   the type of the result." */
/* float, double or long double ([basic.fundamental]/12), or
   [ext:gnu_float128] __float128 */
static bool is_standard_floating(Type type)
{
    switch (type.fundamental_type()) {
    case FundamentalType::Float:
    case FundamentalType::Double:
    case FundamentalType::LongDouble:
    case FundamentalType::Float128:
        return true;
    default:
        return false;
    }
}

Analysed<Type> ConversionRules::usual_arithmetic(Expression &left,
                                                 Expression &right)
{
    /* [expr.arith.conv]/1.1: "If either operand is of scoped enumeration
       type, no conversions are performed; if the other operand does not
       have the same type, the expression is ill-formed." (the callers'
       question); /1.2, /1.5: an unscoped enumeration operand is promoted
       with the integral operands ([conv.prom]) */
    left = promote_enumeration(left);
    right = promote_enumeration(right);
    Type a = left.type().unqualified();
    Type b = right.type().unqualified();
    /* "If either operand is of type long double, the other shall be
       converted to long double."; "Otherwise, if either operand is double,
       the other shall be converted to double."; "Otherwise, if either
       operand is float, the other shall be converted to float." */
    if (a.is_floating_point() || b.is_floating_point()) {
        Type common = Type::fundamental(FundamentalType::Float);
        /* [ext:clang_float16]: of _Float16 or __bf16 and no wider
           floating-point type, the common type is the one of them, of both
           _Float16 (a __bf16 is converted to it, which no conversion does
           otherwise) */
        if (!is_standard_floating(a) && !is_standard_floating(b)) {
            common = a;
            if (!a.is_floating_point())
                common = b;
            if (a.is_floating_point() && b.is_floating_point() && !(a == b))
                common = Type::fundamental(FundamentalType::Float16);
            if (a.fundamental_type() == FundamentalType::Bfloat16 &&
                !(a == common))
                left = Expression(new (context) ConversionExpression(
                    left, common, ConversionKind::FloatingConversion));
            if (b.fundamental_type() == FundamentalType::Bfloat16 &&
                !(b == common))
                right = Expression(new (context) ConversionExpression(
                    right, common, ConversionKind::FloatingConversion));
        } else if (a.fundamental_type() == FundamentalType::Float128 ||
                   b.fundamental_type() == FundamentalType::Float128)
            /* [ext:gnu_float128]: of the higher rank, whatever format long
               double has */
            common = Type::fundamental(FundamentalType::Float128);
        else if (a.fundamental_type() == FundamentalType::LongDouble ||
                 b.fundamental_type() == FundamentalType::LongDouble)
            common = Type::fundamental(FundamentalType::LongDouble);
        else if (a.fundamental_type() == FundamentalType::Double ||
                 b.fundamental_type() == FundamentalType::Double)
            common = Type::fundamental(FundamentalType::Double);
        auto l = arithmetic(left, common);
        if (!l)
            return l.failure();
        auto r = arithmetic(right, common);
        if (!r)
            return r.failure();
        left = **l;
        right = **r;
        return common;
    }
    /* "Otherwise, the integral promotions ([conv.prom]) shall be performed
       on both operands." */
    FundamentalType x = promoted(left);
    FundamentalType y = promoted(right);
    FundamentalType common = x;
    bool x_signed = context.is_signed(x);
    bool y_signed = context.is_signed(y);
    /* "If both operands have the same type, no further conversion is
       needed." */
    if (x == y) {
        common = x;
    } else if (x_signed == y_signed) {
        /* "Otherwise, if both operands have signed integer types or both
           have unsigned integer types, the operand with the type of lesser
           integer conversion rank shall be converted to the type of the
           operand with greater rank." */
        if (integer_rank(y) > integer_rank(x))
            common = y;
    } else {
        FundamentalType u = x;
        FundamentalType s = y;
        if (x_signed) {
            u = y;
            s = x;
        }
        /* "Otherwise, if the operand that has unsigned integer type has
           rank greater than or equal to the rank of the type of the other
           operand, the operand with signed integer type shall be converted
           to the type of the operand with unsigned integer type." */
        if (integer_rank(u) >= integer_rank(s))
            common = u;
        /* "Otherwise, if the type of the operand with signed integer type
           can represent all of the values of the type of the operand with
           unsigned integer type, the operand with unsigned integer type
           shall be converted to the type of the operand with signed integer
           type." */
        else if (context.width(s) > context.width(u))
            common = s;
        /* "Otherwise, both operands shall be converted to the unsigned
           integer type corresponding to the type of the operand with
           signed integer type." */
        else
            common = corresponding_unsigned(s);
    }
    left = integral(left, common);
    right = integral(right, common);
    return Type::fundamental(common);
}

} // namespace cplusplus::sema2
