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
#include "common/int128.h"
#include <fenv.h>
#include <math.h>

#include <algorithm>
#include "common/keep-extremum.h"

#include "common/attributes.h"
#include "../../cplusplus-internal.h"
#include "common/softfloat.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

/* [expr.mul], [expr.add], [expr.shift], [expr.bit.and], [expr.xor],
   [expr.or]: the operator as the shared table's operation */
bool integer_operation_of(PreprocessingOpOrPunc op,
                          common::IntegerOperation &operation)
{
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        operation = common::IntegerOperation::Add;
        return true;
    case PreprocessingOpOrPunc::Minus:
        operation = common::IntegerOperation::Subtract;
        return true;
    case PreprocessingOpOrPunc::Star:
        operation = common::IntegerOperation::Multiply;
        return true;
    case PreprocessingOpOrPunc::Slash:
        operation = common::IntegerOperation::Divide;
        return true;
    case PreprocessingOpOrPunc::Percent:
        operation = common::IntegerOperation::Remainder;
        return true;
    case PreprocessingOpOrPunc::Ampersand:
        operation = common::IntegerOperation::And;
        return true;
    case PreprocessingOpOrPunc::Bar:
        operation = common::IntegerOperation::Or;
        return true;
    case PreprocessingOpOrPunc::Caret:
        operation = common::IntegerOperation::Xor;
        return true;
    case PreprocessingOpOrPunc::LessLess:
        operation = common::IntegerOperation::ShiftLeft;
        return true;
    case PreprocessingOpOrPunc::GreaterGreater:
        operation = common::IntegerOperation::ShiftRight;
        return true;
    default:
        return false;
    }
}

/* [expr.rel], [expr.eq] */
bool comparison_of(PreprocessingOpOrPunc op, common::Comparison &comparison)
{
    switch (op) {
    case PreprocessingOpOrPunc::Less:
        comparison = common::Comparison::Less;
        return true;
    case PreprocessingOpOrPunc::Greater:
        comparison = common::Comparison::Greater;
        return true;
    case PreprocessingOpOrPunc::LessEqual:
        comparison = common::Comparison::LessEqual;
        return true;
    case PreprocessingOpOrPunc::GreaterEqual:
        comparison = common::Comparison::GreaterEqual;
        return true;
    case PreprocessingOpOrPunc::EqualEqual:
        comparison = common::Comparison::Equal;
        return true;
    case PreprocessingOpOrPunc::ExclamationEqual:
        comparison = common::Comparison::NotEqual;
        return true;
    default:
        return false;
    }
}

common::FloatFormat float_format(FundamentalType t)
{
    if (t == FundamentalType::Float)
        return common::FloatFormat::Binary32;
    if (t == FundamentalType::Float16)
        return common::FloatFormat::Binary16;
    if (t == FundamentalType::Bfloat16)
        return common::FloatFormat::BFloat16;
    return common::FloatFormat::Binary64;
}

/* [expr.mul], [expr.add]: a floating-point operator, + - * / */
common::FloatOperation float_operation_of(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
        return common::FloatOperation::Add;
    case PreprocessingOpOrPunc::Minus:
        return common::FloatOperation::Subtract;
    case PreprocessingOpOrPunc::Star:
        return common::FloatOperation::Multiply;
    default:
        return common::FloatOperation::Divide;
    }
}

/* the types folded as floating-point: Clang's __bf16 reaches
   here only as a vector's lanes */
bool folds_as_floating(FundamentalType t)
{
    return fundamental_type_is_floating(t) || t == FundamentalType::Bfloat16;
}

} // namespace

Constness fold_integer(const ImplementationDefinedBehavior &b,
                       PreprocessingOpOrPunc op, common::IntegerType type,
                       common::Int128 p, common::Int128 q, common::Int128 &out)
{
    common::Comparison comparison{};
    if (comparison_of(op, comparison)) {
        out = common::integer_compare(comparison, type.is_signed, p, q);
        return Constness::Constant;
    }
    common::IntegerOperation operation{};
    if (op == PreprocessingOpOrPunc::Tilde)
        operation = common::IntegerOperation::Complement;
    else if (!integer_operation_of(op, operation))
        return Constness::Unknown;
    common::IntegerResult r = common::integer_operate(operation, type, p, q);
    /* [expr.mul]/4: "If the second operand of / or % is zero the behavior
       is undefined. ... if the quotient a/b is representable in the type of
       the result, (a/b)*b + a%b is equal to a; otherwise, the behavior of
       both a/b and a%b is undefined."  [expr.shift]/1: "The behavior is
       undefined if the right operand is negative, or greater than or equal
       to the width of the promoted left operand." */
    if (r.trapped)
        return Constness::NotConstant;
    /* signed overflow: [expr.pre]/4.  [expr.shift]/2: "The value of
       E1 << E2 is the unique value congruent to E1 x 2^E2 modulo 2^N"
       (C++20); before, for a signed E1, "if E1 has a signed type and
       non-negative value, and E1 x 2^E2 is representable in the
       corresponding unsigned type of the result type, then that value,
       converted to the result type, is the resulting value; otherwise, the
       behavior is undefined" (C++17 [expr.shift]/2, CWG1457) */
    if (r.overflowed && !(operation == common::IntegerOperation::ShiftLeft &&
                          b.has(LanguageFeature::ModularLeftShift)))
        return Constness::NotConstant;
    out = r.value;
    return Constness::Constant;
}

/* the rounding mode a pragma sets ([cfenv.syn], C's 7.6.1) applies to the
   operations after it: those before the first such pragma are folded */
SourceFiles::FloatingRoundingMode SemanticAnalysis::floating_pragma_here()
{
    if (!tokens.files.floating_point_pragma_seen)
        return SourceFiles::FloatingRoundingMode::Default;
    if (!floating_at.index())
        return SourceFiles::FloatingRoundingMode::Unknown;
    return tokens.floating_pragma_at(floating_at);
}

namespace
{

/* an operation in a directed rounding mode ([cfenv.syn] FE_DOWNWARD, FE_UPWARD,
   FE_TOWARDZERO) on the host's floating point: common/constant-arithmetic.h
   rounds to nearest only */
VNOINLINE double floating_operation_rounded(FundamentalType t,
                                            PreprocessingOpOrPunc op, double a,
                                            double b, int fe_mode)
{
    int saved = fegetround();
    fesetround(fe_mode);
    double r = 0;
    if (t == FundamentalType::Float) {
        auto fa = static_cast<float>(a);
        auto fb = static_cast<float>(b);
        volatile float x = fa, y = fb, v = 0;
        switch (op) {
        case PreprocessingOpOrPunc::Plus:
            v = x + y;
            break;
        case PreprocessingOpOrPunc::Minus:
            v = x - y;
            break;
        case PreprocessingOpOrPunc::Star:
            v = x * y;
            break;
        default:
            v = x / y;
            break;
        }
        r = v;
    } else {
        volatile double x = a, y = b, v = 0;
        switch (op) {
        case PreprocessingOpOrPunc::Plus:
            v = x + y;
            break;
        case PreprocessingOpOrPunc::Minus:
            v = x - y;
            break;
        case PreprocessingOpOrPunc::Star:
            v = x * y;
            break;
        default:
            v = x / y;
            break;
        }
        r = v;
    }
    fesetround(saved);
    return r;
}

/* [basic.fundamental]/12: an exact or directed double result rounded in the
   same direction to a format of precision bits with minimum exponent
   min_exponent and the largest finite value largest (_Float16, __bf16):
   rounding in one direction twice, through double, gives the once-rounded
   value */
double directed_narrowed(double d, int precision, int min_exponent,
                         double largest, int fe_mode)
{
    if (d == 0 || isinf(d) || isnan(d))
        return d;
    int exponent = ilogb(d);
    common::keep_max(exponent, min_exponent);
    double unit = ldexp(1.0, exponent - (precision - 1));
    double units = d / unit;
    if (fe_mode == FE_DOWNWARD)
        units = floor(units);
    else if (fe_mode == FE_UPWARD)
        units = ceil(units);
    else
        units = trunc(units);
    double r = units * unit;
    if (r > largest) {
        if (fe_mode == FE_UPWARD)
            return HUGE_VAL;
        return largest;
    }
    if (r < -largest) {
        if (fe_mode == FE_DOWNWARD)
            return -HUGE_VAL;
        return -largest;
    }
    return r;
}

} /* namespace */

/*
 * [expr.mul], [expr.add] (on arithmetic operands), [expr.shift],
 * [expr.bit.and], [expr.xor], [expr.or], [expr.rel] and [expr.eq] on
 * operands converted to t; a shift's right operand has its own promoted
 * type right.  A comparison's value is a bool.
 */
Constness fold_binary(const ImplementationDefinedBehavior &b,
                      SourceFiles::FloatingRoundingMode floating_point_pragma,
                      PreprocessingOpOrPunc op, FundamentalType t,
                      FundamentalType right, uint64_t x, uint64_t y,
                      uint64_t &out)
{
    common::Comparison comparison{};
    bool compares = comparison_of(op, comparison);
    /* [ext:gnu_float128] binary128 values are not kept: nothing folded */
    if (t == FundamentalType::Float128 || right == FundamentalType::Float128)
        return Constness::Unknown;
    /* A wider long double's kept operands fit in a double, but its results
       may not.  Microsoft x64 and Darwin use binary64 for long double, so
       the binary64 arithmetic below is exact for their target format. */
    if (t == FundamentalType::LongDouble && b.long_double_fraction_bits != 52 &&
        !compares)
        return Constness::Unknown;
    if (folds_as_floating(t)) {
        double p = floating_value(x), q = floating_value(y);
        common::UInt128 wide_p = common::softfloat_of_double(p),
                        wide_q = common::softfloat_of_double(q);
        if (compares) {
            /* IEEE-754: a NaN is unordered, only != holds */
            out = common::float_compare(comparison, wide_p, wide_q);
            return Constness::Constant;
        }
        /* the rounding mode a pragma sets ([cfenv.syn], C's 7.6.1) */
        using Mode = SourceFiles::FloatingRoundingMode;
        if (floating_point_pragma == Mode::Unknown)
            return Constness::Unknown;
        double r = 0;
        if (floating_point_pragma == Mode::Default ||
            floating_point_pragma == Mode::Tonearest) {
            common::FloatResult result = common::float_operate(
                float_operation_of(op), float_format(t),
                common::FloatRounding::NearestEven, wide_p, wide_q);
            if (!result.folded)
                return Constness::Unknown;
            r = common::softfloat_to_double(result.value);
        } else {
            int fe_mode = FE_TOWARDZERO;
            if (floating_point_pragma == Mode::Downward)
                fe_mode = FE_DOWNWARD;
            else if (floating_point_pragma == Mode::Upward)
                fe_mode = FE_UPWARD;
            r = floating_operation_rounded(t, op, p, q, fe_mode);
            if (t == FundamentalType::Float16)
                r = directed_narrowed(r, 11, -14, 65504.0, fe_mode);
            else if (t == FundamentalType::Bfloat16)
                r = directed_narrowed(r, 8, -126, 0x1.fep127, fe_mode);
        }
        /* [expr.pre]/4: a division by zero or an operation with no
           mathematical result (a NaN) is undefined; a result beyond the
           type's range is the infinity, as clang folds it ([impl.clang]; a conversion
           to a narrower type does the same) */
        if ((op == PreprocessingOpOrPunc::Slash && q == 0) || isnan(r))
            return Constness::NotConstant;
        out = floating_kept(r);
        return Constness::Constant;
    }
    /* (analysis keeps 64 bits; the evaluator folds 128-bit operations) */
    if (fundamental_type_width(b, t) >= 128)
        return Constness::Unknown;
    common::IntegerType type = {.bits = fundamental_type_width(b, t),
                                .is_signed = fundamental_type_is_signed(b, t)};
    common::Int128 p = integer_value(b, t, x), q = 0, r = 0;
    if (compares)
        q = integer_value(b, t, y);
    else
        q = integer_value(b, right, y);
    Constness c = fold_integer(b, op, type, p, q, r);
    if (c != Constness::Constant)
        return c;
    if (compares)
        out = static_cast<uint64_t>(r);
    else
        out = integer_wrap(b, t, static_cast<common::UInt128>(r));
    return Constness::Constant;
}

/*
 * [expr.mul], [expr.add], [expr.rel], [expr.eq] on long double operands of a
 * format wider than a double (x87's, binary128): p and q are binary128 bits
 * already rounded to it.  A comparison gives out 0 or 1 and boolean true.
 */
Constness
fold_long_double_binary(const ImplementationDefinedBehavior &b,
                        SourceFiles::FloatingRoundingMode floating_point_pragma,
                        PreprocessingOpOrPunc op, common::UInt128 p,
                        common::UInt128 q, common::UInt128 &out, bool &boolean)
{
    common::Comparison comparison{};
    boolean = comparison_of(op, comparison);
    if (boolean) {
        out = common::float_compare(comparison, p, q);
        return Constness::Constant;
    }
    if (op != PreprocessingOpOrPunc::Plus &&
        op != PreprocessingOpOrPunc::Minus &&
        op != PreprocessingOpOrPunc::Star && op != PreprocessingOpOrPunc::Slash)
        return Constness::Unknown;
    /* the rounding mode a pragma sets: only to nearest is folded */
    using Mode = SourceFiles::FloatingRoundingMode;
    if (floating_point_pragma != Mode::Default &&
        floating_point_pragma != Mode::Tonearest)
        return Constness::Unknown;
    common::FloatFormat format = common::FloatFormat::Binary128;
    if (b.long_double_fraction_bits == 63)
        format = common::FloatFormat::X87Extended;
    common::FloatResult r =
        common::float_operate(float_operation_of(op), format,
                              common::FloatRounding::NearestEven, p, q);
    if (!r.folded)
        return Constness::Unknown;
    /* [expr.pre]/4: a division by zero or an operation with no mathematical
       result (a NaN) is undefined */
    if ((op == PreprocessingOpOrPunc::Slash &&
         !common::softfloat_is_nonzero(q)) ||
        common::softfloat_is_nan(r.value))
        return Constness::NotConstant;
    out = r.value;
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
    if (op == PreprocessingOpOrPunc::Plus) {
        out = x;
        return Constness::Constant;
    }
    if (op == PreprocessingOpOrPunc::Exclamation) {
        out = !x;
        return Constness::Constant;
    }
    if (folds_as_floating(t)) {
        if (op != PreprocessingOpOrPunc::Minus)
            return Constness::Unknown;
        out = floating_kept(-floating_value(x));
        return Constness::Constant;
    }
    /* (a 128-bit operation is not evaluated here) */
    if (fundamental_type_width(b, t) >= 128)
        return Constness::Unknown;
    common::IntegerType type = {.bits = fundamental_type_width(b, t),
                                .is_signed = fundamental_type_is_signed(b, t)};
    common::Int128 v = integer_value(b, t, x), r = 0;
    Constness c = Constness::Unknown;
    /* [expr.unary.op]/8: "The negative of an unsigned quantity is computed
       by subtracting its value from 2^n": 0 - v */
    if (op == PreprocessingOpOrPunc::Tilde)
        c = fold_integer(b, op, type, v, 0, r);
    else if (op == PreprocessingOpOrPunc::Minus)
        c = fold_integer(b, op, type, 0, v, r);
    if (c == Constness::Constant)
        out = integer_wrap(b, t, static_cast<common::UInt128>(r));
    return c;
}

} // namespace cplusplus
