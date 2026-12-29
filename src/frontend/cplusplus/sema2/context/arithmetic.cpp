/*
 * arithmetic.cpp: the values of the arithmetic operators and conversions
 * (source.h, model/constant-value.h), each in the target's format of its
 * type, over common/constant-arithmetic.h: integers of up to 128 bits and
 * floating-point values held as binary128 bits.  Constant evaluation,
 * narrowing checks and lowering's constants all ask here.
 */
module;

#include <bit>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "common/softfloat.h"

module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

uint64_t SourceReader::integral_value(uint64_t value, FundamentalType to) const
{
    if (to == FundamentalType::Bool)
        return value != 0;
    unsigned bits = width(to);
    if (bits >= 64)
        return value;
    uint64_t mask = (uint64_t{1} << bits) - 1;
    value &= mask;
    /* (a negative value of a signed type: its sign bit extended) */
    if (is_signed(to) && (value >> (bits - 1)) != 0)
        value |= ~mask;
    return value;
}

common::Int128 SourceReader::integer_of(ConstantValue value,
                                        FundamentalType type) const
{
    if (is_big_integer(type))
        return big_integers[value.low].saturated();
    if (has_two_words(type))
        return static_cast<common::Int128>(value.bits());
    if (is_signed(type))
        return static_cast<int64_t>(value.low);
    return value.low;
}

BigInteger SourceReader::big_integer_of(ConstantValue value,
                                        FundamentalType type) const
{
    if (is_big_integer(type))
        return big_integers[value.low];
    return BigInteger::of(integer_of(value, type), is_signed(type));
}

/* [conv.integral]/3 */
ConstantValue SourceReader::kept_big_integer(const BigInteger &number,
                                             FundamentalType type) const
{
    if (type == FundamentalType::Bool)
        return ConstantValue::of(static_cast<uint64_t>(!number.is_zero()));
    BigInteger made = number.wrapped(width(type), is_signed(type));
    if (is_big_integer(type))
        return ConstantValue::of(big_integers.intern(made));
    if (has_two_words(type))
        return {.low = made.word(0), .high = made.word(1)};
    return ConstantValue::of(made.word(0));
}

/* [basic.fundamental]/12 */
common::FloatFormat SourceReader::float_format(FundamentalType type) const
{
    switch (type) {
    case FundamentalType::Float:
        return common::FloatFormat::Binary32;
    case FundamentalType::Double:
        return common::FloatFormat::Binary64;
    case FundamentalType::LongDouble:
        break;
    case FundamentalType::Float16:
    case FundamentalType::Fp16:
        return common::FloatFormat::Binary16;
    case FundamentalType::Bfloat16:
        return common::FloatFormat::BFloat16;
    default:
        return common::FloatFormat::Binary128;
    }
    switch (long_double_fraction_bits()) {
    case 52:
        return common::FloatFormat::Binary64;
    case 63:
        return common::FloatFormat::X87Extended;
    default:
        return common::FloatFormat::Binary128;
    }
}

common::UInt128 SourceReader::binary128_of(ConstantValue value,
                                           FundamentalType type) const
{
    if (has_two_words(type))
        return value.bits();
    return common::softfloat_of_kept(value.low);
}

ConstantValue SourceReader::floating_value(common::UInt128 bits,
                                           FundamentalType type) const
{
    common::UInt128 rounded = common::float_round(float_format(type), bits);
    if (has_two_words(type))
        return ConstantValue::of_bits(rounded);
    return ConstantValue::of(common::softfloat_to_kept(rounded));
}

uint16_t SourceReader::half_storage(uint64_t kept, FundamentalType type) const
{
    auto held = std::bit_cast<double>(kept);
    bool bfloat = type == FundamentalType::Bfloat16;
    if (!isnan(held)) {
        common::UInt128 bits = common::softfloat_of_double(held);
        if (bfloat)
            return common::softfloat_to_bfloat16(bits);
        return common::softfloat_to_half(bits);
    }
    /* (from the double's bits: a conversion of a signaling NaN would quiet
       it) */
    unsigned fraction = 10;
    uint64_t exponent = 0x7c00;
    if (bfloat) {
        fraction = 7;
        exponent = 0x7f80;
    }
    uint64_t payload = kept >> (52 - fraction) & ((1u << fraction) - 1);
    if (!payload)
        payload = 1u << (fraction - 1);
    return static_cast<uint16_t>((kept >> 63) << 15 | exponent | payload);
}

uint64_t SourceReader::half_kept(uint16_t bits, FundamentalType type) const
{
    if (type != FundamentalType::Bfloat16)
        return std::bit_cast<uint64_t>(common::h_to_d(bits));
    if ((bits & 0x7f80) != 0x7f80 || !(bits & 0x7f))
        return std::bit_cast<uint64_t>(common::bf_to_d(bits));
    return static_cast<uint64_t>(bits >> 15) << 63 | UINT64_C(0x7ff) << 52 |
           static_cast<uint64_t>(bits & 0x7f) << 45;
}

void SourceReader::write_floating(ConstantValue value, FundamentalType type,
                                  uint8_t *bytes) const
{
    if (is_half_format(type)) {
        uint16_t half = half_storage(value.low, type);
        memcpy(bytes, &half, sizeof half);
        return;
    }
    common::UInt128 held = binary128_of(value, type);
    switch (float_format(type)) {
    case common::FloatFormat::X87Extended:
        memset(bytes, 0, 16);
        common::softfloat_to_x87(held, bytes);
        return;
    case common::FloatFormat::Binary64: {
        uint64_t d = common::softfloat_to_kept(held);
        memcpy(bytes, &d, sizeof d);
        return;
    }
    default:
        memcpy(bytes, &held, sizeof held);
        return;
    }
}

ConstantValue SourceReader::read_floating(const uint8_t *bytes,
                                          FundamentalType type) const
{
    switch (float_format(type)) {
    case common::FloatFormat::X87Extended:
        return ConstantValue::of_bits(common::softfloat_of_x87(bytes));
    case common::FloatFormat::Binary64: {
        uint64_t d = 0;
        memcpy(&d, bytes, sizeof d);
        return ConstantValue::of_bits(common::softfloat_of_kept(d));
    }
    default: {
        common::UInt128 held = 0;
        memcpy(&held, bytes, sizeof held);
        return ConstantValue::of_bits(held);
    }
    }
}

bool SourceReader::same_number(ConstantValue a, FundamentalType from,
                               ConstantValue b, FundamentalType to) const
{
    if (is_big_integer(from) || is_big_integer(to))
        return big_integer_of(a, from).compare(big_integer_of(b, to)) == 0;
    common::Int128 x = integer_of(a, from);
    common::Int128 y = integer_of(b, to);
    /* (an unsigned type of 128 bits holds what reads as negative) */
    bool below = is_signed(from) && x < 0;
    return x == y && below == (is_signed(to) && y < 0);
}

common::IntegerOperation integer_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Multiply:
        return common::IntegerOperation::Multiply;
    case BinaryOperator::Divide:
        return common::IntegerOperation::Divide;
    case BinaryOperator::Remainder:
        return common::IntegerOperation::Remainder;
    case BinaryOperator::Add:
        return common::IntegerOperation::Add;
    case BinaryOperator::Subtract:
        return common::IntegerOperation::Subtract;
    case BinaryOperator::ShiftLeft:
        return common::IntegerOperation::ShiftLeft;
    case BinaryOperator::ShiftRight:
        return common::IntegerOperation::ShiftRight;
    case BinaryOperator::BitAnd:
        return common::IntegerOperation::And;
    case BinaryOperator::BitXor:
        return common::IntegerOperation::Xor;
    case BinaryOperator::BitOr:
    default:
        return common::IntegerOperation::Or;
    }
}

Optional<common::Comparison> comparison(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Less:
        return common::Comparison::Less;
    case BinaryOperator::Greater:
        return common::Comparison::Greater;
    case BinaryOperator::LessEqual:
        return common::Comparison::LessEqual;
    case BinaryOperator::GreaterEqual:
        return common::Comparison::GreaterEqual;
    case BinaryOperator::Equal:
        return common::Comparison::Equal;
    case BinaryOperator::NotEqual:
        return common::Comparison::NotEqual;
    default:
        return none_value;
    }
}

static bool is_floating(FundamentalType type)
{
    return type == FundamentalType::Float || type == FundamentalType::Double ||
           is_half_format(type) || type == FundamentalType::LongDouble ||
           type == FundamentalType::Float128;
}

static OperationValue valued(ConstantValue value)
{
    return {.value = value, .fault = OperationFault::None};
}

static OperationValue valued(uint64_t value)
{
    return valued(ConstantValue::of(value));
}

/* an integer of `type` as its value is kept: of one word, the low one */
static ConstantValue kept_integer(common::Int128 value, FundamentalType type)
{
    if (has_two_words(type))
        return ConstantValue::of_bits(static_cast<common::UInt128>(value));
    return ConstantValue::of(static_cast<uint64_t>(value));
}

static OperationValue faulted(OperationFault fault)
{
    return {.value = {}, .fault = fault};
}

OperationValue SourceReader::overflowed(ConstantValue value,
                                        const BigInteger &exact) const
{
    auto width = static_cast<unsigned>(exact.bits() + 1);
    FundamentalType type = bit_int_type(width, false);
    return {.value = value,
            .fault = OperationFault::Overflow,
            .exact = kept_big_integer(exact, type),
            .exact_type = type};
}

/* [conv.fpint]/1: "The conversion truncates; that is, the fractional part
   is discarded.  The behavior is undefined if the truncated value cannot
   be represented in the destination type." */
static OperationValue truncated(common::UInt128 value, unsigned bits,
                                bool is_signed, FundamentalType to)
{
    int exponent = static_cast<int>(value >> 112 & 0x7FFF) - 16383;
    bool negative = (value >> 127) != 0;
    if (exponent >= 128)
        return faulted(OperationFault::OutOfRange);
    /* (of the magnitude: the sign cleared) */
    common::UInt128 sign = static_cast<common::UInt128>(1) << 127;
    auto magnitude = static_cast<common::UInt128>(
        common::softfloat_to_integer_wrapping(value & ~sign));
    common::UInt128 limit = 0;
    unsigned ranged = bits;
    if (is_signed)
        ranged = bits - 1;
    if (ranged < 128)
        limit = static_cast<common::UInt128>(1) << ranged;
    bool within = ranged >= 128 || magnitude < limit;
    if (negative && !is_signed)
        within = !magnitude;
    else if (negative)
        within = magnitude <= limit;
    if (!within)
        return faulted(OperationFault::OutOfRange);
    if (negative)
        magnitude = 0 - magnitude;
    return valued(kept_integer(static_cast<common::Int128>(magnitude), to));
}

/* the bits after the first that a value of the format has */
static int fraction_bits(common::FloatFormat format)
{
    switch (format) {
    case common::FloatFormat::Binary16:
        return 10;
    case common::FloatFormat::BFloat16:
        return 7;
    case common::FloatFormat::Binary32:
        return 23;
    case common::FloatFormat::Binary64:
        return 52;
    case common::FloatFormat::X87Extended:
        return VSOFTFLOAT_X87_80;
    default:
        return 112;
    }
}

/* [conv.fpint]/1 to a type of any width */
OperationValue SourceReader::big_truncated(common::UInt128 value,
                                           FundamentalType to) const
{
    BigInteger number = BigInteger::of_binary128(value);
    if (!number.fits(width(to), is_signed(to)))
        return faulted(OperationFault::OutOfRange);
    return valued(kept_big_integer(number, to));
}

OperationValue SourceReader::converted_value(ConstantValue value,
                                             FundamentalType from,
                                             FundamentalType to) const
{
    if (!is_floating(from)) {
        if (is_big_integer(from) || is_big_integer(to)) {
            BigInteger number = big_integer_of(value, from);
            if (is_floating(to))
                return valued(floating_value(
                    number.to_binary128(fraction_bits(float_format(to))), to));
            return valued(kept_big_integer(number, to));
        }
        common::Int128 number = integer_of(value, from);
        if (to == FundamentalType::Bool)
            return valued(static_cast<uint64_t>(number != 0));
        if (!is_floating(to)) {
            common::Int128 made = common::integer_extend(
                {.bits = width(to), .is_signed = is_signed(to)},
                static_cast<common::UInt128>(number));
            return valued(kept_integer(made, to));
        }
        /* [conv.fpint]/2: "If the value being converted is in the range
           of values that can be represented but the value cannot be
           represented exactly, it is an implementation-defined choice of
           either the next lower or higher representable value": the
           nearest, as the targets' conversion instructions round (once,
           to the destination's format) */
        return valued(floating_value(
            common::softfloat_of_integer_with_precision(
                number, is_signed(from), fraction_bits(float_format(to))),
            to));
    }
    common::UInt128 held = binary128_of(value, from);
    /* [conv.bool]/1: "A zero value ... is converted to false; any other
       value is converted to true" (a NaN is no zero) */
    if (to == FundamentalType::Bool)
        return valued(
            static_cast<uint64_t>(common::softfloat_is_nonzero(held) ||
                                  common::softfloat_is_nan(held)));
    /* [conv.double]/1 (a value beyond the destination's range is the
       infinity, as clang folds it, [impl.clang]); [conv.fpprom]/1: the
       value unchanged.  A conversion between two types quiets a signaling
       NaN, its payload kept ([impl.clang]) */
    if (is_floating(to)) {
        if (from != to && common::softfloat_is_nan(held))
            held |= common::UInt128{1} << 111;
        return valued(floating_value(held, to));
    }
    if (common::softfloat_is_nan(held) || common::softfloat_is_infinity(held))
        return faulted(OperationFault::OutOfRange);
    if (is_big_integer(to))
        return big_truncated(held, to);
    return truncated(held, width(to), is_signed(to), to);
}

static common::FloatOperation floating_operation(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Add:
        return common::FloatOperation::Add;
    case BinaryOperator::Subtract:
        return common::FloatOperation::Subtract;
    case BinaryOperator::Multiply:
        return common::FloatOperation::Multiply;
    default:
        return common::FloatOperation::Divide;
    }
}

/* binary_value of integral operands one of which is wide */
OperationValue SourceReader::big_binary(BinaryOperator op, ConstantValue left,
                                        FundamentalType left_type,
                                        ConstantValue right,
                                        FundamentalType right_type) const
{
    BigInteger a = big_integer_of(left, left_type);
    BigInteger b = big_integer_of(right, right_type);
    if (auto compared = comparison(op)) {
        int order = a.compare(b);
        return valued(static_cast<uint64_t>(
            common::integer_compare(*compared, true, order, 0)));
    }
    BigInteger made;
    switch (op) {
    case BinaryOperator::ShiftLeft:
    case BinaryOperator::ShiftRight: {
        if (b.is_negative())
            return faulted(OperationFault::ShiftCountNegative);
        common::Int128 count = b.saturated();
        if (count >= width(left_type))
            return faulted(OperationFault::ShiftCountTooLarge);
        if (op == BinaryOperator::ShiftRight)
            made = a.shifted_right(static_cast<uint64_t>(count));
        else
            made = a.shifted_left(static_cast<uint64_t>(count));
        /* [expr.shift]/2: never an overflow */
        return valued(kept_big_integer(made, left_type));
    }
    case BinaryOperator::Divide:
    case BinaryOperator::Remainder:
        if (b.is_zero())
            return faulted(OperationFault::DivisionByZero);
        made = a.divided(b, op == BinaryOperator::Remainder);
        break;
    case BinaryOperator::Multiply:
        made = a.times(b);
        break;
    case BinaryOperator::Add:
        made = a.plus(b);
        break;
    case BinaryOperator::Subtract:
        made = a.minus(b);
        break;
    default:
        made = a.combined(op, b);
        break;
    }
    ConstantValue kept = kept_big_integer(made, left_type);
    /* (/4: a % b of a quotient that is none of the type's, too) */
    if (op == BinaryOperator::Remainder)
        made = a.divided(b, false);
    if (is_signed(left_type) && !made.fits(width(left_type), true))
        return overflowed(kept, made);
    return valued(kept);
}

OperationValue SourceReader::binary_value(BinaryOperator op, ConstantValue left,
                                          FundamentalType left_type,
                                          ConstantValue right,
                                          FundamentalType right_type) const
{
    /* [expr.mul], [expr.add], [expr.rel], [expr.eq] of floating-point
       operands of the type `left_type` */
    if (is_floating(left_type)) {
        common::UInt128 a = binary128_of(left, left_type);
        common::UInt128 b = binary128_of(right, left_type);
        /* IEEE-754: a NaN is unordered, only != holds */
        if (auto compared = comparison(op))
            return valued(
                static_cast<uint64_t>(common::float_compare(*compared, a, b)));
        /* [expr.mul]/4: "If the second operand of / or % is zero the
           behavior is undefined" */
        if (op == BinaryOperator::Divide && !common::softfloat_is_nonzero(b) &&
            !common::softfloat_is_nan(b))
            return faulted(OperationFault::DivisionByZero);
        common::FloatResult result = common::float_operate(
            floating_operation(op), float_format(left_type),
            common::FloatRounding::NearestEven, a, b);
        if (!result.folded)
            return faulted(OperationFault::NotModelled);
        /* [expr.pre]/4: an operation with no mathematical result (a NaN)
           is undefined; a result beyond the type's range is the infinity,
           as clang folds it ([impl.clang]) */
        if (common::softfloat_is_nan(result.value))
            return faulted(OperationFault::NotANumber);
        return valued(floating_value(result.value, left_type));
    }
    if (is_big_integer(left_type) || is_big_integer(right_type))
        return big_binary(op, left, left_type, right, right_type);
    unsigned bits = width(left_type);
    bool is_signed = this->is_signed(left_type);
    common::Int128 a = integer_of(left, left_type);
    common::Int128 b = integer_of(right, right_type);
    if (auto compared = comparison(op))
        return valued(static_cast<uint64_t>(
            common::integer_compare(*compared, is_signed, a, b)));
    bool shift =
        op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight;
    if (shift && b < 0 && this->is_signed(right_type))
        return faulted(OperationFault::ShiftCountNegative);
    if (shift && static_cast<common::UInt128>(b) >= bits)
        return faulted(OperationFault::ShiftCountTooLarge);
    if ((op == BinaryOperator::Divide || op == BinaryOperator::Remainder) &&
        b == 0)
        return faulted(OperationFault::DivisionByZero);
    common::IntegerResult result = common::integer_operate(
        integer_operation(op), {.bits = bits, .is_signed = is_signed}, a, b);
    ConstantValue value = kept_integer(result.value, left_type);
    /* [expr.shift]/2: "the unique value congruent to E1 × 2^E2 modulo
       2^N": a left shift never overflows (C++20) */
    if (!result.trapped && (!result.overflowed || shift))
        return valued(value);
    BigInteger x = BigInteger::of(a, is_signed);
    BigInteger y = BigInteger::of(b, is_signed);
    /* (the one quotient that overflows is -a's) */
    BigInteger exact = x.negated();
    if (op == BinaryOperator::Add)
        exact = x.plus(y);
    else if (op == BinaryOperator::Subtract)
        exact = x.minus(y);
    else if (op == BinaryOperator::Multiply)
        exact = x.times(y);
    return overflowed(value, exact);
}

OperationValue SourceReader::unary_value(UnaryOperator op,
                                         ConstantValue operand,
                                         FundamentalType type) const
{
    /* [ext:gnu_complex]: of a real value */
    if (op == UnaryOperator::Real)
        return valued(operand);
    if (op == UnaryOperator::Imag)
        return valued(ConstantValue::of(0));
    /* [expr.unary.op]/8: the negative of a floating-point value: its sign
       flipped (of a NaN and a zero too) */
    if (is_floating(type)) {
        if (op == UnaryOperator::Minus && has_two_words(type))
            operand.high ^= uint64_t{1} << 63;
        else if (op == UnaryOperator::Minus)
            operand.low ^= uint64_t{1} << 63;
        return valued(operand);
    }
    unsigned bits = width(type);
    bool is_signed = this->is_signed(type);
    common::Int128 a = integer_of(operand, type);
    switch (op) {
    case UnaryOperator::Plus:
        return valued(operand);
    case UnaryOperator::Not:
        return valued(static_cast<uint64_t>(a == 0));
    case UnaryOperator::Complement:
    case UnaryOperator::Minus:
    case UnaryOperator::Real:
    case UnaryOperator::Imag:
        break;
    }
    if (is_big_integer(type)) {
        BigInteger made = big_integers[operand.low];
        if (op == UnaryOperator::Complement)
            made = made.complement();
        else
            made = made.negated();
        ConstantValue kept = kept_big_integer(made, type);
        if (is_signed && !made.fits(bits, true))
            return overflowed(kept, made);
        return valued(kept);
    }
    common::IntegerOperation operation = common::IntegerOperation::Negate;
    if (op == UnaryOperator::Complement)
        operation = common::IntegerOperation::Complement;
    common::IntegerResult result = common::integer_operate(
        operation, {.bits = bits, .is_signed = is_signed}, a, 0);
    ConstantValue value = kept_integer(result.value, type);
    if (!result.overflowed)
        return valued(value);
    return overflowed(value, BigInteger::of(a, is_signed).negated());
}

} // namespace cplusplus::sema2

} // extern "C++"
