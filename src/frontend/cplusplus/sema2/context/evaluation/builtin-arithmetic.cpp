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

/* (an unsigned number of up to 128 bits: <bit>'s functions of its words) */
static unsigned leading_zeros(common::UInt128 x)
{
    if (auto high = static_cast<uint64_t>(x >> 64))
        return static_cast<unsigned>(std::countl_zero(high));
    return 64 +
           static_cast<unsigned>(std::countl_zero(static_cast<uint64_t>(x)));
}

static unsigned trailing_zeros(common::UInt128 x)
{
    if (auto low = static_cast<uint64_t>(x))
        return static_cast<unsigned>(std::countr_zero(low));
    return 64 + static_cast<unsigned>(
                    std::countr_zero(static_cast<uint64_t>(x >> 64)));
}

static unsigned ones_of(common::UInt128 x)
{
    return static_cast<unsigned>(std::popcount(static_cast<uint64_t>(x)) +
                                 std::popcount(static_cast<uint64_t>(x >> 64)));
}

static common::UInt128 reversed(common::UInt128 x, unsigned width)
{
    common::UInt128 made = 0;
    for (unsigned i = 0; i < width; i++)
        made |= (x >> i & 1) << (width - 1 - i);
    return made;
}

static common::UInt128 byte_swapped(common::UInt128 x, unsigned width)
{
    auto low = static_cast<uint64_t>(x);
    if (width <= 64)
        return std::byteswap(low) >> (64 - width);
    return static_cast<common::UInt128>(std::byteswap(low)) << 64 |
           std::byteswap(static_cast<uint64_t>(x >> 64));
}

static common::UInt128 rotated(common::UInt128 x, common::Int128 count,
                               unsigned width, bool right)
{
    /* (a _BitInt's width is any number, and a negative count turns the
       other way) */
    auto turns = static_cast<int>(count % static_cast<int>(width));
    if (turns < 0)
        turns += static_cast<int>(width);
    auto by = static_cast<unsigned>(turns);
    if (right)
        by = (width - by) % width;
    if (by == 0)
        return x;
    return x << by | x >> (width - by);
}

/* the bit operations of `x`, an unsigned number of `width` bits; none: one
   that has no value (the zeros of zero), or no such builtin */
static Optional<common::UInt128> bit_value(BuiltinId id, common::UInt128 x,
                                           unsigned width)
{
    common::UInt128 inverted = ~x & (~common::UInt128{0} >> (128 - width));
    auto leading = [&](common::UInt128 y) {
        return common::UInt128{leading_zeros(y) - (128 - width)};
    };
    auto trailing = [&](common::UInt128 y) {
        return common::UInt128{std::min(trailing_zeros(y), width)};
    };
    common::UInt128 none = 0;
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
        return common::UInt128{ones_of(x)};
    case BuiltinId::StdcCountZeros:
        return common::UInt128{ones_of(inverted)};
    case BuiltinId::Parity:
        return common::UInt128{ones_of(x) & 1};
    case BuiltinId::StdcHasSingleBit:
        return common::UInt128{ones_of(x) == 1};
    case BuiltinId::Ffs:
    case BuiltinId::StdcFirstTrailingOne:
        if (x == 0)
            return none;
        return trailing(x) + 1;
    case BuiltinId::StdcFirstTrailingZero:
        if (inverted == 0)
            return none;
        return trailing(inverted) + 1;
    case BuiltinId::StdcFirstLeadingOne:
        if (x == 0)
            return none;
        return leading(x) + 1;
    case BuiltinId::StdcFirstLeadingZero:
        if (inverted == 0)
            return none;
        return leading(inverted) + 1;
    case BuiltinId::StdcBitWidth:
        return width - leading(x);
    case BuiltinId::StdcBitFloor:
        if (x == 0)
            return none;
        return common::UInt128{1} << (127 - leading_zeros(x));
    case BuiltinId::StdcBitCeil:
        if (x <= 1)
            return common::UInt128{1};
        /* (past the width it is 0) */
        return common::UInt128{2} << (127 - leading_zeros(x - 1));
    case BuiltinId::Clrsb: {
        common::UInt128 folded = x;
        if (x >> (width - 1) & 1)
            folded = inverted;
        return leading(folded) - 1;
    }
    case BuiltinId::Bswap:
    case BuiltinId::Bswapg:
        return byte_swapped(x, width);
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

static Optional<common::UInt128> widened(Optional<uint64_t> value)
{
    if (!value)
        return none_value;
    return common::UInt128{*value};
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

/* the value of a call whose arguments all are numbers, an integer's extended
   to 128 bits as its type's signedness says; none: the call has no value, or
   is no such builtin's */
Optional<common::UInt128>
Evaluator::arithmetic_builtin(Expression call, BuiltinId id,
                              CheckedSpan<const common::UInt128> operands,
                              CheckedSpan<const common::UInt128> floats) const
{
    Type first = (*call.arguments().begin()).type();
    if (first.is_floating_point()) {
        uint32_t least = least_exponent(context, first.representation());
        if (operands.size() == 1)
            return widened(classified(id, floats[0], least));
        if (id == BuiltinId::IsFpClass)
            return common::UInt128{
                (floating_class(floats[0], least) & operands[1]) != 0};
        return widened(compared(id, floats[0], floats[1]));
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
    common::UInt128 mask = ~common::UInt128{0} >> (128 - width);
    common::UInt128 x = operands[0] & mask;
    Optional<common::UInt128> made;
    switch (id) {
    case BuiltinId::RotateLeft:
    case BuiltinId::StdcRotateLeft:
        made =
            rotated(x, static_cast<common::Int128>(operands[1]), width, false) &
            mask;
        break;
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateRight:
        made =
            rotated(x, static_cast<common::Int128>(operands[1]), width, true) &
            mask;
        break;
    case BuiltinId::AlignUp:
        made = (operands[0] + operands[1] - 1) & ~(operands[1] - 1);
        break;
    case BuiltinId::AlignDown:
        made = operands[0] & ~(operands[1] - 1);
        break;
    case BuiltinId::IsAligned:
        return common::UInt128{(operands[0] & (operands[1] - 1)) == 0};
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
    if (call.type().is_int128())
        return made;
    return common::UInt128{context.integral_value(
        static_cast<uint64_t>(*made), call.type().representation())};
}

} // namespace cplusplus::sema2
