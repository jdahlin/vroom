/* The operations of constant folding: common/constant-arithmetic.h. */
#include "common/int128.h"
#include "common/constant-arithmetic.h"

#include "common/checked-arithmetic.h"
#include "common/softfloat.h"

namespace common
{

namespace
{

using Unsigned = common::UInt128;

bool comparison_of(Comparison comparison, bool less, bool equal)
{
    switch (comparison) {
    case Comparison::Less:
        return less;
    case Comparison::LessEqual:
        return less || equal;
    case Comparison::Greater:
        return !less && !equal;
    case Comparison::GreaterEqual:
        return !less;
    case Comparison::Equal:
        return equal;
    case Comparison::NotEqual:
        return !equal;
    }
    return false;
}

/* + - *: computed with the host's overflow checks in 128 bits; signed
   overflow is that, or a result the narrower type does not hold */
IntegerResult additive(IntegerOperation operation, IntegerType type,
                       common::Int128 a, common::Int128 b)
{
    common::Int128 wide = 0;
    bool fits = false;
    switch (operation) {
    case IntegerOperation::Add:
        fits = checked_add(a, b, &wide);
        break;
    case IntegerOperation::Multiply:
        fits = checked_multiply(a, b, &wide);
        break;
    default:
        fits = checked_subtract(a, b, &wide);
        break;
    }
    common::Int128 value = integer_extend(type, static_cast<Unsigned>(wide));
    bool overflowed = type.is_signed && (!fits || value != wide);
    return {.value = value, .overflowed = overflowed, .trapped = false};
}

IntegerResult division(IntegerOperation operation, IntegerType type,
                       common::Int128 a, common::Int128 b)
{
    bool quotient = operation == IntegerOperation::Divide;
    if (!b)
        return {.value = 0, .overflowed = false, .trapped = true};
    if (!type.is_signed) {
        auto x = static_cast<Unsigned>(a), y = static_cast<Unsigned>(b);
        Unsigned r = x % y;
        if (quotient)
            r = x / y;
        return {.value = integer_extend(type, r),
                .overflowed = false,
                .trapped = false};
    }
    if (b == -1) {
        /* not computed with the host's division, which traps on the least
           128-bit value */
        Unsigned least = static_cast<Unsigned>(1) << (type.bits - 1);
        bool overflows = a == integer_extend(type, least);
        common::Int128 value = 0;
        if (quotient)
            value = integer_extend(type, -static_cast<Unsigned>(a));
        return {.value = value,
                .overflowed = quotient && overflows,
                .trapped = overflows};
    }
    common::Int128 r = a % b;
    if (quotient)
        r = a / b;
    return {.value = r, .overflowed = false, .trapped = false};
}

IntegerResult shift(IntegerOperation operation, IntegerType type,
                    common::Int128 a, common::Int128 count)
{
    if (count < 0 || count >= type.bits)
        return {.value = 0, .overflowed = false, .trapped = true};
    auto n = static_cast<int>(count);
    if (operation == IntegerOperation::ShiftRight) {
        /* a is extended to 128 bits: the host's shift of its own
           signedness is the type's */
        auto r = static_cast<common::Int128>(static_cast<Unsigned>(a) >> n);
        if (type.is_signed)
            r = a >> n;
        return {.value = r, .overflowed = false, .trapped = false};
    }
    bool lost = n && (static_cast<Unsigned>(a) >>
                      (type.bits - static_cast<unsigned>(n))) != 0;
    return {.value = integer_extend(type, static_cast<Unsigned>(a) << n),
            .overflowed = type.is_signed && (a < 0 || lost),
            .trapped = false};
}

int float_precision(FloatFormat format)
{
    if (format == FloatFormat::X87Extended)
        return VSOFTFLOAT_X87_80;
    return 112;
}

bool is_signaling(Unsigned v)
{
    return softfloat_is_nan(v) && !(v >> 111 & 1);
}

} // namespace

int float_fraction_bits(FloatFormat format)
{
    switch (format) {
    case FloatFormat::Binary16:
        return 10;
    case FloatFormat::BFloat16:
        return 7;
    case FloatFormat::Binary32:
        return 23;
    case FloatFormat::Binary64:
        return 52;
    case FloatFormat::X87Extended:
        return VSOFTFLOAT_X87_80;
    case FloatFormat::Binary128:
        break;
    }
    return 112;
}

uint32_t float_class(FloatFormat format, Unsigned v)
{
    const uint32_t exponent = static_cast<uint32_t>(v >> 112) & 0x7fff;
    /* the exponent, in binary128, of the format's smallest normal number */
    uint32_t least = 1;
    if (format == FloatFormat::Binary16)
        least = 16383 - 14;
    else if (format == FloatFormat::BFloat16 || format == FloatFormat::Binary32)
        least = 16383 - 126;
    else if (format == FloatFormat::Binary64)
        least = 16383 - 1022;
    if (is_signaling(v))
        return FloatClassSignalingNan;
    if (softfloat_is_nan(v))
        return FloatClassQuietNan;
    const bool negative = (v >> 127) != 0;
    if (exponent == 0x7fff)
        return negative ? FloatClassNegativeInfinity
                        : FloatClassPositiveInfinity;
    if (!softfloat_is_nonzero(v))
        return negative ? FloatClassNegativeZero : FloatClassPositiveZero;
    if (exponent < least)
        return negative ? FloatClassNegativeSubnormal
                        : FloatClassPositiveSubnormal;
    return negative ? FloatClassNegativeNormal : FloatClassPositiveNormal;
}

common::Int128 integer_extend(IntegerType type, Unsigned v)
{
    if (type.bits >= 128)
        return static_cast<common::Int128>(v);
    Unsigned one = 1, mask = (one << type.bits) - 1;
    v &= mask;
    if (type.is_signed && (v >> (type.bits - 1) & 1))
        v |= ~mask;
    return static_cast<common::Int128>(v);
}

IntegerResult integer_operate(IntegerOperation operation, IntegerType type,
                              common::Int128 a, common::Int128 b)
{
    a = integer_extend(type, static_cast<Unsigned>(a));
    if (operation == IntegerOperation::ShiftLeft ||
        operation == IntegerOperation::ShiftRight)
        return shift(operation, type, a, b);
    b = integer_extend(type, static_cast<Unsigned>(b));
    Unsigned bits = 0;
    switch (operation) {
    case IntegerOperation::Add:
    case IntegerOperation::Subtract:
    case IntegerOperation::Multiply:
        return additive(operation, type, a, b);
    case IntegerOperation::Negate:
        return additive(IntegerOperation::Subtract, type, 0, a);
    case IntegerOperation::Divide:
    case IntegerOperation::Remainder:
        return division(operation, type, a, b);
    case IntegerOperation::And:
        bits = static_cast<Unsigned>(a & b);
        break;
    case IntegerOperation::Or:
        bits = static_cast<Unsigned>(a | b);
        break;
    case IntegerOperation::Xor:
        bits = static_cast<Unsigned>(a ^ b);
        break;
    case IntegerOperation::Complement:
        bits = static_cast<Unsigned>(~a);
        break;
    case IntegerOperation::ShiftLeft:
    case IntegerOperation::ShiftRight:
        break; /* above */
    }
    return {.value = integer_extend(type, bits),
            .overflowed = false,
            .trapped = false};
}

bool integer_compare(Comparison comparison, bool is_signed, common::Int128 a,
                     common::Int128 b)
{
    bool less = static_cast<Unsigned>(a) < static_cast<Unsigned>(b);
    if (is_signed)
        less = a < b;
    return comparison_of(comparison, less, a == b);
}

Unsigned float_round(FloatFormat format, Unsigned v)
{
    if (softfloat_is_nan(v)) {
        /* the payload bits the format has; a NaN left with none would be
           an infinity, so that one is quieted */
        Unsigned cut = v & ~((static_cast<Unsigned>(1)
                              << (112 - float_fraction_bits(format))) -
                             1);
        if (softfloat_is_infinity(cut))
            cut |= static_cast<Unsigned>(1) << 111;
        return cut;
    }
    switch (format) {
    case FloatFormat::Binary16:
        return softfloat_of_double(h_to_d(softfloat_to_half(v)));
    case FloatFormat::BFloat16:
        return softfloat_of_double(bf_to_d(softfloat_to_bfloat16(v)));
    case FloatFormat::Binary32:
        return softfloat_of_double(softfloat_to_float(v));
    case FloatFormat::Binary64:
        return softfloat_of_double(softfloat_to_double(v));
    case FloatFormat::X87Extended:
        return softfloat_to_precision(v, VSOFTFLOAT_X87_80);
    case FloatFormat::Binary128:
        break;
    }
    return v;
}

Unsigned float_of_integer(FloatFormat format, common::Int128 v, bool is_signed)
{
    return float_round(format, softfloat_of_integer_with_precision(
                                   v, is_signed, float_fraction_bits(format)));
}

FloatResult float_operate(FloatOperation operation, FloatFormat format,
                          FloatRounding rounding, Unsigned a, Unsigned b)
{
    FloatResult result = {.value = 0,
                          .folded = rounding == FloatRounding::NearestEven,
                          .invalid = is_signaling(a) || is_signaling(b),
                          .divided_by_zero = false,
                          .overflowed = false};
    if (softfloat_is_nan(a) || softfloat_is_nan(b)) {
        Unsigned nan = b;
        if (softfloat_is_nan(a))
            nan = a;
        result.value = nan | static_cast<Unsigned>(1) << 111;
        return result;
    }
    /* binary128 has more than twice a double's precision, so rounding its
       result again to a narrower format gives that format's own */
    int p = float_precision(format);
    Unsigned r = 0;
    switch (operation) {
    case FloatOperation::Add:
        r = softfloat_add_with_precision(a, b, p);
        break;
    case FloatOperation::Subtract:
        r = softfloat_subtract_with_precision(a, b, p);
        break;
    case FloatOperation::Multiply:
        r = softfloat_multiply_with_precision(a, b, p);
        break;
    case FloatOperation::Divide:
        r = softfloat_divide_with_precision(a, b, p);
        result.divided_by_zero = !softfloat_is_nonzero(b) &&
                                 softfloat_is_nonzero(a) &&
                                 !softfloat_is_infinity(a);
        break;
    }
    result.value = float_round(format, r);
    if (softfloat_is_nan(r))
        result.invalid = true;
    result.overflowed = softfloat_is_infinity(result.value) &&
                        !softfloat_is_infinity(a) &&
                        !softfloat_is_infinity(b) && !result.divided_by_zero;
    return result;
}

bool float_compare(Comparison comparison, Unsigned a, Unsigned b)
{
    int k = softfloat_compare(a, b);
    if (k == 2)
        return comparison == Comparison::NotEqual;
    return comparison_of(comparison, k < 0, k == 0);
}

} // namespace common
