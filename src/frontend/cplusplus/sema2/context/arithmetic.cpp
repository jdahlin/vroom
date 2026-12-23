/*
 * arithmetic.cpp: the values of the arithmetic operators and conversions
 * (source.h, model/constant-value.h), each in the target's format of its
 * type, over common/constant-arithmetic.h: integers of up to 128 bits and
 * floating-point values held as binary128 bits.  Constant evaluation,
 * narrowing checks and lowering's constants all ask here.
 */
#include "source.h"

#include "common/constant-arithmetic.h"
#include "common/softfloat.h"
#include <bit>
#include <math.h>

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
    if (has_two_words(type))
        return static_cast<common::Int128>(value.bits());
    if (is_signed(type))
        return static_cast<int64_t>(value.low);
    return value.low;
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
    auto held = std::bit_cast<double>(value.low);
    /* (a signaling NaN of a _Float16 stays one, which the conversion of a
       double would quiet) */
    if ((type == FundamentalType::Float16 ||
         type == FundamentalType::Bfloat16) &&
        isnan(held))
        return static_cast<common::UInt128>(value.low >> 63) << 127 |
               static_cast<common::UInt128>(0x7fff) << 112 |
               static_cast<common::UInt128>(value.low & 0xfffffffffffff) << 60;
    return common::softfloat_of_double(held);
}

ConstantValue SourceReader::floating_value(common::UInt128 bits,
                                           FundamentalType type) const
{
    common::UInt128 rounded = common::float_round(float_format(type), bits);
    if (has_two_words(type))
        return ConstantValue::of_bits(rounded);
    return ConstantValue::of(
        std::bit_cast<uint64_t>(common::softfloat_to_double(rounded)));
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
    if (type == FundamentalType::Float16 || type == FundamentalType::Bfloat16) {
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
        double d = common::softfloat_to_double(held);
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
        double d = 0;
        memcpy(&d, bytes, sizeof d);
        return ConstantValue::of_bits(common::softfloat_of_double(d));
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
           type == FundamentalType::Float16 ||
           type == FundamentalType::Bfloat16 ||
           type == FundamentalType::LongDouble ||
           type == FundamentalType::Float128;
}

static OperationValue valued(ConstantValue value)
{
    return {.value = value, .fault = OperationFault::None, .exact = 0};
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
    return {.value = {}, .fault = fault, .exact = 0};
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

OperationValue SourceReader::converted_value(ConstantValue value,
                                             FundamentalType from,
                                             FundamentalType to) const
{
    if (!is_floating(from)) {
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
        int precision = 112;
        switch (float_format(to)) {
        case common::FloatFormat::Binary16:
            precision = 10;
            break;
        case common::FloatFormat::BFloat16:
            precision = 7;
            break;
        case common::FloatFormat::Binary32:
            precision = 23;
            break;
        case common::FloatFormat::Binary64:
            precision = 52;
            break;
        case common::FloatFormat::X87Extended:
            precision = VSOFTFLOAT_X87_80;
            break;
        default:
            break;
        }
        return valued(
            floating_value(common::softfloat_of_integer_with_precision(
                               number, is_signed(from), precision),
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
       value unchanged */
    if (is_floating(to))
        return valued(floating_value(held, to));
    if (common::softfloat_is_nan(held) || common::softfloat_is_infinity(held))
        return faulted(OperationFault::OutOfRange);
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

OperationValue SourceReader::binary_value(BinaryOperator op, ConstantValue left,
                                          FundamentalType left_type,
                                          ConstantValue right,
                                          FundamentalType right_type) const
{
    /* [expr.mul], [expr.add], [expr.rel], [expr.eq] of floating-point
       operands of the type `left_type` */
    if (is_floating(left_type)) {
        /* (the rounding mode a pragma sets, [cfenv.syn]: not modelled) */
        if (tokens.files.floating_point_pragma_seen)
            return faulted(OperationFault::NotModelled);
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
    /* (two values of at most 64 bits: their sum, difference and product
       are exact in 128; the one quotient that overflows is -a's; wider
       operands' exact value is not kept) */
    common::Int128 exact = 0;
    if (bits <= 64) {
        exact = -a;
        if (op == BinaryOperator::Add)
            exact = a + b;
        else if (op == BinaryOperator::Subtract)
            exact = a - b;
        else if (op == BinaryOperator::Multiply)
            exact = a * b;
    }
    return {.value = value, .fault = OperationFault::Overflow, .exact = exact};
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
    common::IntegerOperation operation = common::IntegerOperation::Negate;
    if (op == UnaryOperator::Complement)
        operation = common::IntegerOperation::Complement;
    common::IntegerResult result = common::integer_operate(
        operation, {.bits = bits, .is_signed = is_signed}, a, 0);
    ConstantValue value = kept_integer(result.value, type);
    if (!result.overflowed)
        return valued(value);
    common::Int128 exact = 0;
    if (bits <= 64)
        exact = -a;
    return {.value = value, .fault = OperationFault::Overflow, .exact = exact};
}

} // namespace cplusplus::sema2
