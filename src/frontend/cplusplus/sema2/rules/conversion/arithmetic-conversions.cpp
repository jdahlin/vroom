/*
 * arithmetic-conversions.cpp: [expr.arith.conv] Usual arithmetic
 * conversions, of integral, floating-point and unscoped enumeration
 * operands (the model has no long double values yet).
 */
module;

#include <initializer_list>
module cplusplus;

import :internal;
import :rules_conversion;
import :context;

extern "C++" {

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

/* [expr.arith.conv]/1: of which a floating-point type is one, "If either
   operand is of type long double, the other shall be converted to long
   double.", "Otherwise, if either operand is double, the other shall be
   converted to double.", "Otherwise, if either operand is float, the other
   shall be converted to float." */
static Type common_floating(Type a, Type b)
{
    /* [ext:clang_float16]: of _Float16 or __bf16 and no wider
       floating-point type, the common type is the one of them, of both
       _Float16 */
    if (!is_standard_floating(a) && !is_standard_floating(b)) {
        if (a.is_floating_point() && b.is_floating_point() && !(a == b))
            return Type::fundamental(FundamentalType::Float16);
        if (a.is_floating_point())
            return a;
        return b;
    }
    /* [ext:gnu_float128]: of the higher rank, whatever format long double
       has */
    for (FundamentalType each :
         {FundamentalType::Float128, FundamentalType::LongDouble,
          FundamentalType::Double})
        if (a.fundamental_type() == each || b.fundamental_type() == each)
            return Type::fundamental(each);
    return Type::fundamental(FundamentalType::Float);
}

/* /1.5 of promoted integral operands */
FundamentalType ConversionRules::common_integral(FundamentalType x,
                                                 FundamentalType y) const
{
    bool x_signed = context.is_signed(x);
    bool y_signed = context.is_signed(y);
    /* "If both operands have the same type, no further conversion is
       needed." */
    if (x == y)
        return x;
    /* "Otherwise, if both operands have signed integer types or both
       have unsigned integer types, the operand with the type of lesser
       integer conversion rank shall be converted to the type of the
       operand with greater rank." */
    if (x_signed == y_signed) {
        if (integer_rank(y) > integer_rank(x))
            return y;
        return x;
    }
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
        return u;
    /* "Otherwise, if the type of the operand with signed integer type
       can represent all of the values of the type of the operand with
       unsigned integer type, the operand with unsigned integer type
       shall be converted to the type of the operand with signed integer
       type." */
    if (context.width(s) > context.width(u))
        return s;
    /* "Otherwise, both operands shall be converted to the unsigned
       integer type corresponding to the type of the operand with
       signed integer type." */
    return corresponding_unsigned(s);
}

/* [ext:gnu_complex], [impl.clang]: the parts' types as the arithmetic
   types' common one, a complex operand not promoted and a real one
   promoted; a real operand stays real */
Analysed<Type> ConversionRules::complex_arithmetic(Expression &left,
                                                   Expression &right)
{
    Type a = left.type().unqualified();
    Type b = right.type().unqualified();
    auto x = a.as_complex();
    auto y = b.as_complex();
    if (x)
        a = x->part();
    if (y)
        b = y->part();
    Type common = Type::fundamental(FundamentalType::Int);
    if (a.is_floating_point() || b.is_floating_point()) {
        common = common_floating(a, b);
    } else {
        FundamentalType m = a.fundamental_type();
        FundamentalType n = b.fundamental_type();
        if (!x)
            m = promoted(left);
        if (!y)
            n = promoted(right);
        common = Type::fundamental(common_integral(m, n));
    }
    Type complex = context.complex_of(common);
    for (Expression *operand : {&left, &right}) {
        Type to = common;
        if (operand->type().as_complex())
            to = complex;
        if (operand->type().unqualified() == to)
            continue;
        if (to == complex) {
            auto converted = to_complex(*operand, to);
            if (!converted)
                return converted.failure();
            *operand = *converted;
            continue;
        }
        auto converted = arithmetic(*operand, to);
        if (!converted)
            return converted.failure();
        *operand = **converted;
    }
    return complex;
}

/* "The purpose is to yield a common type, which is also the type of the
   result." */
Analysed<Type> ConversionRules::usual_arithmetic(Expression &left,
                                                 Expression &right)
{
    /* [expr.arith.conv]/1.1: "If either operand is of scoped enumeration
       type, no conversions are performed; if the other operand does not
       have the same type, the expression is ill-formed." (the callers'
       question); /1.2, /1.5: an unscoped enumeration operand is promoted
       with the integral operands ([conv.prom]) */
    left = promote_half(promote_enumeration(left));
    right = promote_half(promote_enumeration(right));
    Type a = left.type().unqualified();
    Type b = right.type().unqualified();
    if (a.as_complex() || b.as_complex())
        return complex_arithmetic(left, right);
    if (a.is_floating_point() || b.is_floating_point()) {
        Type common = common_floating(a, b);
        /* (a __bf16 is converted to _Float16, which no conversion does
           otherwise) */
        for (Expression *operand : {&left, &right}) {
            Type type = operand->type().unqualified();
            if (type.fundamental_type() == FundamentalType::Bfloat16 &&
                !(type == common))
                *operand = Expression(new (context) ConversionExpression(
                    *operand, common, ConversionKind::FloatingConversion));
        }
        for (Expression *operand : {&left, &right}) {
            auto converted = arithmetic(*operand, common);
            if (!converted)
                return converted.failure();
            *operand = **converted;
        }
        return common;
    }
    /* "Otherwise, the integral promotions ([conv.prom]) shall be performed
       on both operands." */
    FundamentalType common = common_integral(promoted(left), promoted(right));
    left = integral(left, common);
    right = integral(right, common);
    return Type::fundamental(common);
}

} // namespace cplusplus::sema2

} // extern "C++"
