/*
 * folding.cpp: the operators of the arithmetic types on values, as
 * expression_meaning keeps them (an integer sign- or zero-extended to 64
 * bits, a float or double as binary64 bits).  Analysis folds with them as
 * it builds the tree (binary-expression.cpp, unary-expression.cpp), and the
 * evaluator of constant expressions runs the tree with them
 * (constant-evaluation.cpp): one set of rules for both.
 *
 * Each answers constant with the value in out, not_constant for what
 * [expr.pre]/4 makes undefined ("If during the evaluation of an expression,
 * the result is not mathematically defined or not in the range of
 * representable values for its type, the behavior is undefined", and
 * [expr.const]/5.7 a core constant expression may not), or unknown for what
 * is not folded here: long double, 128-bit integers, a floating-point
 * operation whose rounding a pragma may change.
 */
#include <math.h>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* [expr.mul], [expr.add]: the value of a floating-point operation in type
   t: computed in float for float, so that each operation rounds as the
   target's does, and rounded to binary16 for [ext:clang_float16] _Float16 */
double floating_operation(FundamentalType t, PreprocessingOpOrPunc op, double a,
                          double b)
{
    if (t == FundamentalType::float_) {
        float x = static_cast<float>(a), y = static_cast<float>(b), r = 0;
        switch (op) {
        case PreprocessingOpOrPunc::PLUS:
            r = x + y;
            break;
        case PreprocessingOpOrPunc::MINUS:
            r = x - y;
            break;
        case PreprocessingOpOrPunc::STAR:
            r = x * y;
            break;
        default:
            r = x / y;
            break;
        }
        return r;
    }
    double r = 0;
    switch (op) {
    case PreprocessingOpOrPunc::PLUS:
        r = a + b;
        break;
    case PreprocessingOpOrPunc::MINUS:
        r = a - b;
        break;
    case PreprocessingOpOrPunc::STAR:
        r = a * b;
        break;
    default:
        r = a / b;
        break;
    }
    if (t == FundamentalType::float16)
        return half_rounded(r);
    return r;
}

bool folded_comparison(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::LESS:
    case PreprocessingOpOrPunc::GREATER:
    case PreprocessingOpOrPunc::LESS_EQUAL:
    case PreprocessingOpOrPunc::GREATER_EQUAL:
    case PreprocessingOpOrPunc::EQUAL_EQUAL:
    case PreprocessingOpOrPunc::EXCLAMATION_EQUAL:
        return true;
    default:
        return false;
    }
}

/* [expr.rel]/6: "each of the operators shall yield true if the specified
   relationship is true and false if it is false"; [expr.eq] the same */
bool comparison_value(PreprocessingOpOrPunc op, bool less, bool equal)
{
    switch (op) {
    case PreprocessingOpOrPunc::LESS:
        return less;
    case PreprocessingOpOrPunc::GREATER:
        return !less && !equal;
    case PreprocessingOpOrPunc::LESS_EQUAL:
        return less || equal;
    case PreprocessingOpOrPunc::GREATER_EQUAL:
        return !less;
    case PreprocessingOpOrPunc::EQUAL_EQUAL:
        return equal;
    default:
        return !equal;
    }
}

} // namespace

/* the rounding mode a pragma sets ([cfenv.syn], C's 7.6.1) applies to the
   operations after it: those before the first such pragma are folded */
bool SemanticAnalysis::floating_pragma_here()
{
    if (!tokens.files.floating_point_pragma_seen)
        return false;
    if (!floating_at.index())
        return true;
    return tokens.floating_pragma_at(floating_at);
}

/*
 * [expr.mul], [expr.add] (on arithmetic operands), [expr.shift],
 * [expr.bit.and], [expr.xor], [expr.or], [expr.rel] and [expr.eq] on
 * operands converted to t; a shift's right operand has its own promoted
 * type right.  A comparison's value is a bool.
 */
Constness fold_binary(const ImplementationDefinedBehavior &b,
                      bool floating_point_pragma, PreprocessingOpOrPunc op,
                      FundamentalType t, FundamentalType right, uint64_t x,
                      uint64_t y, uint64_t &out)
{
    bool comparison = folded_comparison(op);
    /* [ext:gnu_float128] binary128 values are not kept: nothing folded */
    if (t == FundamentalType::float128 || right == FundamentalType::float128)
        return Constness::Unknown;
    /* a long double's values are exact in a double, its results need not
       be: comparisons only */
    if (t == FundamentalType::long_double && !comparison)
        return Constness::Unknown;
    if (fundamental_type_is_floating(t)) {
        double p = floating_value(x), q = floating_value(y);
        if (comparison) {
            if (p != p || q != q)
                return Constness::Unknown;
            out = comparison_value(op, p < q, p == q);
            return Constness::Constant;
        }
        /* the rounding mode a pragma sets ([cfenv.syn], C's 7.6.1) */
        if (floating_point_pragma)
            return Constness::Unknown;
        double r = floating_operation(t, op, p, q);
        /* [expr.pre]/4: a division by zero or an operation with no
           mathematical result (a NaN) is undefined; a result beyond the
           type's range is the infinity, as clang folds it ([impl.clang]; a conversion
           to a narrower type does the same) */
        if ((op == PreprocessingOpOrPunc::SLASH && q == 0) || isnan(r))
            return Constness::NotConstant;
        out = floating_kept(r);
        return Constness::Constant;
    }
    /* (a 128-bit operation is not evaluated here: integer_kept_exactly) */
    if (fundamental_type_width(b, t) >= 128)
        return Constness::Unknown;
    __int128 p = integer_value(b, t, x);
    if (comparison) {
        __int128 q = integer_value(b, t, y);
        out = comparison_value(op, p < q, p == q);
        return Constness::Constant;
    }
    __int128 q = integer_value(b, right, y);
    bool is_signed = fundamental_type_is_signed(b, t);
    unsigned width = fundamental_type_width(b, t);
    bool shift = op == PreprocessingOpOrPunc::LESS_LESS ||
                 op == PreprocessingOpOrPunc::GREATER_GREATER;
    __int128 r = 0;
    switch (op) {
    case PreprocessingOpOrPunc::PLUS:
        r = p + q;
        break;
    case PreprocessingOpOrPunc::MINUS:
        r = p - q;
        break;
    case PreprocessingOpOrPunc::STAR:
        if (is_signed)
            r = p * q;
        else
            r = static_cast<__int128>(static_cast<unsigned __int128>(p) *
                                          static_cast<unsigned __int128>(q) &
                                      ~static_cast<uint64_t>(0));
        break;
    case PreprocessingOpOrPunc::SLASH:
    case PreprocessingOpOrPunc::PERCENT:
        /* [expr.mul]/4: "If the second operand of / or % is zero the
           behavior is undefined. ... if the quotient a/b is representable
           in the type of the result, (a/b)*b + a%b is equal to a; otherwise,
           the behavior of both a/b and a%b is undefined." */
        if (q == 0)
            return Constness::NotConstant;
        if (is_signed && !integer_holds(b, t, p / q))
            return Constness::NotConstant;
        if (op == PreprocessingOpOrPunc::SLASH)
            r = p / q;
        else
            r = p % q;
        break;
    case PreprocessingOpOrPunc::AMPERSAND:
        r = p & q;
        break;
    case PreprocessingOpOrPunc::CARET:
        r = p ^ q;
        break;
    case PreprocessingOpOrPunc::BAR:
        r = p | q;
        break;
    case PreprocessingOpOrPunc::LESS_LESS:
    case PreprocessingOpOrPunc::GREATER_GREATER:
        /* [expr.shift]/1: "The behavior is undefined if the right operand
           is negative, or greater than or equal to the width of the
           promoted left operand." */
        if (q < 0 || q >= width)
            return Constness::NotConstant;
        if (op == PreprocessingOpOrPunc::GREATER_GREATER) {
            /* [expr.shift]/3: "The value of E1 >> E2 is E1/2^E2, rounded
               down." */
            r = p >> static_cast<int>(q);
            break;
        }
        /* [expr.shift]/2: "The value of E1 << E2 is the unique value
           congruent to E1 x 2^E2 modulo 2^N" (C++20); before, for a signed
           E1, "if E1 has a signed type and non-negative value, and
           E1 x 2^E2 is representable in the corresponding unsigned type of
           the result type, then that value, converted to the result type,
           is the resulting value; otherwise, the behavior is undefined"
           (C++17 [expr.shift]/2, CWG1457) */
        r = static_cast<__int128>(static_cast<unsigned __int128>(p)
                                  << static_cast<int>(q));
        if (is_signed && !b.has(LanguageFeature::modular_left_shift) &&
            (p < 0 || (r >> width) != 0))
            return Constness::NotConstant;
        break;
    default:
        return Constness::Unknown;
    }
    /* signed overflow: [expr.pre]/4 */
    if (is_signed && !shift && !integer_holds(b, t, r))
        return Constness::NotConstant;
    out = integer_wrap(b, t, static_cast<unsigned __int128>(r));
    return Constness::Constant;
}

/*
 * [expr.unary.op]/7, /8, /9, /10: unary +, -, ~ on an operand promoted to
 * t, ! on one converted to bool.
 */
Constness fold_unary(const ImplementationDefinedBehavior &b,
                     PreprocessingOpOrPunc op, FundamentalType t, uint64_t x,
                     uint64_t &out)
{
    if (op == PreprocessingOpOrPunc::PLUS) {
        out = x;
        return Constness::Constant;
    }
    if (op == PreprocessingOpOrPunc::EXCLAMATION) {
        out = !x;
        return Constness::Constant;
    }
    if (fundamental_type_is_floating(t)) {
        if (op != PreprocessingOpOrPunc::MINUS)
            return Constness::Unknown;
        out = floating_kept(-floating_value(x));
        return Constness::Constant;
    }
    /* (a 128-bit operation is not evaluated here) */
    if (fundamental_type_width(b, t) >= 128)
        return Constness::Unknown;
    __int128 v = integer_value(b, t, x);
    if (op == PreprocessingOpOrPunc::TILDE) {
        out = integer_wrap(b, t, ~static_cast<unsigned __int128>(v));
        return Constness::Constant;
    }
    if (op != PreprocessingOpOrPunc::MINUS)
        return Constness::Unknown;
    /* [expr.unary.op]/8: "The negative of an unsigned quantity is computed
       by subtracting its value from 2^n"; a signed one that overflows is
       undefined ([expr.pre]/4) */
    if (fundamental_type_is_signed(b, t) && !integer_holds(b, t, -v))
        return Constness::NotConstant;
    out = integer_wrap(b, t, static_cast<unsigned __int128>(-v));
    return Constness::Constant;
}

} // namespace cplusplus
