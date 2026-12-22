/*
 * builtin-arithmetic.cpp: [impl.clang] the values of the builtins that
 * compute with numbers alone: bits counted, swapped and rotated,
 * floating-point values classified and compared, integers aligned
 * (evaluator.h; what lower/builtins.cpp emits of run-time operands).
 */
#include <bit>
#include "common/softfloat.h"
#include "evaluator.h"

namespace cplusplus::sema2
{

static uint64_t reversed(uint64_t x, unsigned width)
{
    uint64_t made = 0;
    for (unsigned i = 0; i < width; i++)
        made |= (x >> i & 1) << (width - 1 - i);
    return made;
}

static uint64_t rotated(uint64_t x, uint64_t count, unsigned width, bool right)
{
    auto by = static_cast<unsigned>(count & (width - 1));
    if (right)
        by = (width - by) & (width - 1);
    if (by == 0)
        return x;
    return x << by | x >> (width - by);
}

/* the bit operations of `x`, an unsigned number of `width` bits; none: one
   that has no value (the zeros of zero), or no such builtin */
static Optional<uint64_t> bit_value(BuiltinId id, uint64_t x, unsigned width)
{
    uint64_t inverted = ~x & (~uint64_t{0} >> (64 - width));
    auto leading = [&](uint64_t y) {
        return static_cast<uint64_t>(std::countl_zero(y)) - (64 - width);
    };
    auto trailing = [&](uint64_t y) {
        return uint64_t{std::min<unsigned>(
            static_cast<unsigned>(std::countr_zero(y)), width)};
    };
    switch (id) {
    case BuiltinId::Clz:
    case BuiltinId::Clzg:
        if (x == 0)
            return none_value;
        return leading(x);
    case BuiltinId::Ctz:
    case BuiltinId::Ctzg:
        if (x == 0)
            return none_value;
        return trailing(x);
    case BuiltinId::StdcLeadingZeros:
        return leading(x);
    case BuiltinId::StdcLeadingOnes:
        return leading(inverted);
    case BuiltinId::StdcTrailingZeros:
        return trailing(x);
    case BuiltinId::StdcTrailingOnes:
        return trailing(inverted);
    case BuiltinId::Popcount:
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
        return static_cast<uint64_t>(std::popcount(x));
    case BuiltinId::StdcCountZeros:
        return static_cast<uint64_t>(std::popcount(inverted));
    case BuiltinId::Parity:
        return static_cast<uint64_t>(std::popcount(x) & 1);
    case BuiltinId::StdcHasSingleBit:
        return static_cast<uint64_t>(std::has_single_bit(x));
    case BuiltinId::Ffs:
    case BuiltinId::StdcFirstTrailingOne:
        if (x == 0)
            return uint64_t{0};
        return trailing(x) + 1;
    case BuiltinId::StdcFirstTrailingZero:
        if (inverted == 0)
            return uint64_t{0};
        return trailing(inverted) + 1;
    case BuiltinId::StdcFirstLeadingOne:
        if (x == 0)
            return uint64_t{0};
        return leading(x) + 1;
    case BuiltinId::StdcFirstLeadingZero:
        if (inverted == 0)
            return uint64_t{0};
        return leading(inverted) + 1;
    case BuiltinId::StdcBitWidth:
        return width - leading(x);
    case BuiltinId::StdcBitFloor:
        return std::bit_floor(x);
    case BuiltinId::StdcBitCeil:
        if (x <= 1)
            return uint64_t{1};
        /* (past the width it is 0) */
        return uint64_t{2} << (63 - std::countl_zero(x - 1));
    case BuiltinId::Clrsb: {
        uint64_t folded = x;
        if (x >> (width - 1) & 1)
            folded = inverted;
        return leading(folded) - 1;
    }
    case BuiltinId::Bswap:
    case BuiltinId::Bswapg:
        return std::byteswap(x) >> (64 - width);
    case BuiltinId::Bitreverse:
    case BuiltinId::Bitreverseg:
        return reversed(x, width);
    default:
        return none_value;
    }
}

/* the classes of a number as __builtin_isfpclass's mask has them; `bits`:
   its value in binary128's form, `least`: the exponent of its format's
   smallest normal number there */
static uint32_t floating_class(common::UInt128 bits, uint32_t least)
{
    auto exponent = static_cast<uint32_t>(bits >> 112) & 0x7fff;
    common::UInt128 fraction = bits & ((common::UInt128{1} << 112) - 1);
    if (exponent == 0x7fff && fraction != 0) {
        if (bits >> 111 & 1)
            return 0x2;
        return 0x1;
    }
    uint32_t negative = 0x8;
    uint32_t positive = 0x100;
    if (exponent == 0 && fraction == 0) {
        negative = 0x20;
        positive = 0x40;
    } else if (exponent == 0x7fff) {
        negative = 0x4;
        positive = 0x200;
    } else if (exponent < least) {
        negative = 0x10;
        positive = 0x80;
    }
    if (bits >> 127 & 1)
        return negative;
    return positive;
}

static Optional<uint64_t> classified(BuiltinId id, common::UInt128 bits,
                                     uint32_t least)
{
    uint32_t of = floating_class(bits, least);
    uint32_t wanted = 0;
    switch (id) {
    case BuiltinId::IsNan:
        wanted = 0x3;
        break;
    case BuiltinId::IsInf:
        wanted = 0x204;
        break;
    case BuiltinId::IsFinite:
        wanted = 0x1f8;
        break;
    case BuiltinId::IsNormal:
        wanted = 0x108;
        break;
    case BuiltinId::IsSubnormal:
        wanted = 0x90;
        break;
    case BuiltinId::IsZero:
        wanted = 0x60;
        break;
    case BuiltinId::IsSignaling:
        wanted = 0x1;
        break;
    case BuiltinId::Signbit:
        return static_cast<uint64_t>(bits >> 127 & 1);
    case BuiltinId::IsInfSign:
        if (of == 0x4)
            return ~uint64_t{0};
        wanted = 0x200;
        break;
    default:
        return none_value;
    }
    return static_cast<uint64_t>((of & wanted) != 0);
}

static Optional<uint64_t> compared(BuiltinId id, common::UInt128 x,
                                   common::UInt128 y)
{
    /* (-1, 0, 1; 2 unordered) */
    int order = common::softfloat_compare(x, y);
    switch (id) {
    case BuiltinId::IsGreater:
        return static_cast<uint64_t>(order == 1);
    case BuiltinId::IsGreaterEqual:
        return static_cast<uint64_t>(order == 1 || order == 0);
    case BuiltinId::IsLess:
        return static_cast<uint64_t>(order == -1);
    case BuiltinId::IsLessEqual:
        return static_cast<uint64_t>(order == -1 || order == 0);
    case BuiltinId::IsLessGreater:
        return static_cast<uint64_t>(order == -1 || order == 1);
    case BuiltinId::IsUnordered:
        return static_cast<uint64_t>(order == 2);
    default:
        return none_value;
    }
}

/* the exponent in binary128 of the smallest normal number of a format */
static uint32_t least_exponent(const Context &context, FundamentalType type)
{
    switch (context.float_format(type)) {
    case common::FloatFormat::Binary16:
        return 16383 - 14;
    case common::FloatFormat::Binary32:
    case common::FloatFormat::BFloat16:
        return 16383 - 126;
    case common::FloatFormat::Binary64:
        return 16383 - 1022;
    default:
        return 1;
    }
}

/* the value of a call whose arguments all are numbers of at most 64 bits;
   none: the call has no value, or is no such builtin's */
Optional<uint64_t>
Evaluator::arithmetic_builtin(Expression call, BuiltinId id,
                              CheckedSpan<const uint64_t> operands,
                              CheckedSpan<const common::UInt128> floats) const
{
    Type first = (*call.arguments().begin()).type();
    if (first.is_floating_point()) {
        uint32_t least = least_exponent(context, first.representation());
        if (operands.size() == 1)
            return classified(id, floats[0], least);
        if (id == BuiltinId::IsFpClass)
            return static_cast<uint64_t>(
                (floating_class(floats[0], least) & operands[1]) != 0);
        return compared(id, floats[0], floats[1]);
    }
    if (id == BuiltinId::FpClassify) {
        Type of = first;
        for (Expression argument : call.arguments())
            of = argument.type();
        switch (floating_class(floats[5],
                               least_exponent(context, of.representation()))) {
        case 0x1:
        case 0x2:
            return operands[0];
        case 0x4:
        case 0x200:
            return operands[1];
        case 0x8:
        case 0x100:
            return operands[2];
        case 0x10:
        case 0x80:
            return operands[3];
        default:
            return operands[4];
        }
    }
    if (!first.is_integral() && !first.is_enumeration())
        return none_value;
    unsigned width = context.width(first.representation());
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    uint64_t x = operands[0] & mask;
    Optional<uint64_t> made;
    switch (id) {
    case BuiltinId::RotateLeft:
    case BuiltinId::StdcRotateLeft:
        made = rotated(x, operands[1], width, false) & mask;
        break;
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateRight:
        made = rotated(x, operands[1], width, true) & mask;
        break;
    case BuiltinId::AlignUp:
        made = (operands[0] + operands[1] - 1) & ~(operands[1] - 1);
        break;
    case BuiltinId::AlignDown:
        made = operands[0] & ~(operands[1] - 1);
        break;
    case BuiltinId::IsAligned:
        return static_cast<uint64_t>((operands[0] & (operands[1] - 1)) == 0);
    default:
        made = bit_value(id, x, width);
        /* (__builtin_clzg's and __builtin_ctzg's second operand is the
           answer for zero) */
        if (!made && operands.size() == 2 && x == 0)
            made = operands[1];
        break;
    }
    if (!made)
        return none_value;
    return context.integral_value(*made, call.type().representation());
}

} // namespace cplusplus::sema2
