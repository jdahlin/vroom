/*
 * builtin-arithmetic.cpp: [impl.clang] the values of the builtins that
 * compute with numbers alone: bits counted, swapped and rotated,
 * floating-point values classified and compared, integers aligned
 * (evaluator.h; what lower/builtins.cpp emits of run-time operands).
 */
module;

#include <array>
#include <bit>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [impl.clang]: the operation of frontend/builtin-fold.h's vfold_integer a
   builtin is */
static Optional<VfoldOp> integer_operation_of(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Clz:
    case BuiltinId::Clzg:
        return VfoldClz;
    case BuiltinId::Ctz:
    case BuiltinId::Ctzg:
        return VfoldCtz;
    case BuiltinId::Ffs:
    case BuiltinId::StdcFirstTrailingOne:
        return VfoldFfs;
    case BuiltinId::Popcount:
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
        return VfoldPopcount;
    case BuiltinId::Parity:
        return VfoldParity;
    case BuiltinId::Clrsb:
        return VfoldClrsb;
    case BuiltinId::Bswap:
    case BuiltinId::Bswapg:
        return VfoldBswap;
    case BuiltinId::Bitreverse:
    case BuiltinId::Bitreverseg:
        return VfoldBitreverse;
    default:
        return none_value;
    }
}

/* ... of its vfold_stdc ([stdbit.h.syn]) */
static Optional<VfoldStdcKind> stdc_operation_of(BuiltinId id)
{
    switch (id) {
    case BuiltinId::StdcLeadingZeros:
        return VfoldStdcLeadingZeros;
    case BuiltinId::StdcLeadingOnes:
        return VfoldStdcLeadingOnes;
    case BuiltinId::StdcTrailingOnes:
        return VfoldStdcTrailingOnes;
    case BuiltinId::StdcFirstLeadingZero:
        return VfoldStdcFirstLeadingZero;
    case BuiltinId::StdcFirstLeadingOne:
        return VfoldStdcFirstLeadingOne;
    case BuiltinId::StdcFirstTrailingZero:
        return VfoldStdcFirstTrailingZero;
    case BuiltinId::StdcCountZeros:
        return VfoldStdcCountZeros;
    case BuiltinId::StdcBitWidth:
        return VfoldStdcBitWidth;
    case BuiltinId::StdcHasSingleBit:
        return VfoldStdcHasSingleBit;
    case BuiltinId::StdcBitCeil:
        return VfoldStdcBitCeil;
    case BuiltinId::StdcBitFloor:
        return VfoldStdcBitFloor;
    case BuiltinId::StdcRotateLeft:
        return VfoldStdcRotateLeftBy;
    case BuiltinId::StdcRotateRight:
        return VfoldStdcRotateRightBy;
    default:
        return none_value;
    }
}

/* [impl.clang]: the bit operations of `x`, an unsigned number of `width`
   bits, with a rotation's `count`; none: one that has no value (the zeros of
   zero), or no such builtin */
static Optional<common::UInt128> bit_value(BuiltinId id, common::UInt128 x,
                                           unsigned width,
                                           common::UInt128 count,
                                           bool count_negative)
{
    common::UInt128 made = 0;
    if (auto operation = integer_operation_of(id)) {
        if (!vfold_integer(*operation, x, width, &made))
            return none_value;
        return made;
    }
    if (auto kind = stdc_operation_of(id)) {
        if (!vfold_stdc(*kind, x, width, count, count_negative, &made))
            return none_value;
        return made;
    }
    switch (id) {
    case BuiltinId::StdcTrailingZeros:
        return common::UInt128{vfold_trailing_zeros_of(x, width)};
    case BuiltinId::RotateLeft:
        return vfold_rotate(x, width, count, 0);
    case BuiltinId::RotateRight:
        return vfold_rotate(x, width, count, 1);
    default:
        return none_value;
    }
}

/* [impl.clang]: ... of its fold_float_class or fold_float_compare */
static Optional<VfoldOp> float_operation_of(BuiltinId id)
{
    switch (id) {
    case BuiltinId::IsNan:
        return VfoldIsnan;
    case BuiltinId::IsInf:
        return VfoldIsinf;
    case BuiltinId::IsInfSign:
        return VfoldIsinfSign;
    case BuiltinId::IsFinite:
        return VfoldIsfinite;
    case BuiltinId::IsNormal:
        return VfoldIsnormal;
    case BuiltinId::IsSubnormal:
        return VfoldIssubnormal;
    case BuiltinId::IsZero:
        return VfoldIszero;
    case BuiltinId::IsSignaling:
        return VfoldIssignaling;
    case BuiltinId::Signbit:
        return VfoldSignbit;
    case BuiltinId::IsGreater:
        return VfoldIsgreater;
    case BuiltinId::IsGreaterEqual:
        return VfoldIsgreaterequal;
    case BuiltinId::IsLess:
        return VfoldIsless;
    case BuiltinId::IsLessEqual:
        return VfoldIslessequal;
    case BuiltinId::IsLessGreater:
        return VfoldIslessgreater;
    case BuiltinId::IsUnordered:
        return VfoldIsunordered;
    default:
        return none_value;
    }
}

/* [impl.clang]: the value of a call whose arguments all are numbers, an
   integer's extended to 128 bits as its type's signedness says; none: the call
   has no value, or is no such builtin's */
Optional<common::UInt128>
Evaluator::arithmetic_builtin(Expression call, BuiltinId id,
                              CheckedSpan<const common::UInt128> operands,
                              CheckedSpan<const common::UInt128> floats) const
{
    Type first = (*call.arguments().begin()).type();
    if (first.is_floating_point()) {
        common::FloatFormat format =
            context.float_format(first.representation());
        if (id == BuiltinId::IsFpClass)
            return common::UInt128{
                (common::float_class(format, floats[0]) & operands[1]) != 0};
        auto operation = float_operation_of(id);
        int result = 0;
        if (!operation)
            return none_value;
        if (operands.size() == 1) {
            if (!frontend::fold_float_class(*operation, format, floats[0],
                                            &result))
                return none_value;
        } else if (!frontend::fold_float_compare(*operation, floats[0],
                                                 floats[1], &result)) {
            return none_value;
        }
        /* (__builtin_isinf_sign's -1 in the 64 bits a value is kept in) */
        return common::UInt128{static_cast<uint64_t>(int64_t{result})};
    }
    if (id == BuiltinId::FpClassify) {
        Type of = first;
        for (Expression argument : call.arguments())
            of = argument.type();
        uint32_t is = common::float_class(
            context.float_format(of.representation()), floats[5]);
        if (is & common::FloatClassNan)
            return operands[0];
        if (is & common::FloatClassInfinity)
            return operands[1];
        if (is & common::FloatClassNormal)
            return operands[2];
        if (is & common::FloatClassSubnormal)
            return operands[3];
        return operands[4];
    }
    if (!first.is_integral() && !first.is_enumeration())
        return none_value;
    unsigned width = context.width(first.representation());
    /* (bswapg and bitreverseg of one bit: itself) */
    if ((id == BuiltinId::Bswapg || id == BuiltinId::Bitreverseg) &&
        !first.is_enumeration() &&
        first.fundamental_type() == FundamentalType::Bool)
        return operands[0];
    common::UInt128 mask = ~common::UInt128{0} >> (128 - width);
    common::UInt128 x = operands[0] & mask;
    Optional<common::UInt128> made;
    switch (id) {
    case BuiltinId::AlignUp:
        made = (operands[0] + operands[1] - 1) & ~(operands[1] - 1);
        break;
    case BuiltinId::AlignDown:
        made = operands[0] & ~(operands[1] - 1);
        break;
    case BuiltinId::IsAligned:
        return common::UInt128{(operands[0] & (operands[1] - 1)) == 0};
    default: {
        common::UInt128 count = 0;
        bool count_negative = false;
        if (operands.size() == 2) {
            count = operands[1];
            Type second = first;
            for (Expression argument : call.arguments())
                second = argument.type();
            count_negative = context.is_signed(second.representation()) &&
                             static_cast<common::Int128>(count) < 0;
        }
        made = bit_value(id, x, width, count, count_negative);
        /* (__builtin_clzg's and __builtin_ctzg's second operand is the
           answer for zero) */
        if (!made && operands.size() == 2 && x == 0)
            made = operands[1];
        break;
    }
    }
    if (!made)
        return none_value;
    /* (a result wider than integral_value's 64 bits: of its own width, as
       its signedness extends it) */
    uint32_t of = context.width(call.type().representation());
    if (of > 64) {
        common::UInt128 kept = ~common::UInt128{0} >> (128 - of);
        common::UInt128 value = *made & kept;
        if (context.is_signed(call.type().representation()) &&
            (value >> (of - 1)) != 0)
            value |= ~kept;
        return value;
    }
    return common::UInt128{context.integral_value(
        static_cast<uint64_t>(*made), call.type().representation())};
}

/* ---- [ext:clang_bit_int]: of more than 128 bits ---- */

static uint32_t set_bits(const BigInteger &x)
{
    uint32_t count = 0;
    for (uint32_t limb : x.limbs())
        count += static_cast<uint32_t>(std::popcount(limb));
    return count;
}

static uint32_t trailing_zeros(const BigInteger &x, uint32_t width)
{
    uint32_t count = 0;
    for (uint32_t limb : x.limbs()) {
        if (limb)
            return count + static_cast<uint32_t>(std::countr_zero(limb));
        count += 32;
    }
    return width;
}

/* `width` bits of `x` in the opposite order, or its bytes */
static BigInteger reversed(const BigInteger &x, uint32_t width, uint32_t unit)
{
    BigInteger made;
    BigInteger mask =
        BigInteger::power_of_two(unit).minus(BigInteger::of(1, false));
    for (uint32_t at = 0; at < width; at += unit)
        made = made.shifted_left(unit).combined(
            BinaryOperator::BitOr,
            x.shifted_right(at).combined(BinaryOperator::BitAnd, mask));
    return made;
}

static BigInteger number(uint64_t value)
{
    return BigInteger::of(static_cast<common::Int128>(value), false);
}

/* the value of `x`, a number of `width` bits without a sign; false:
   it has none (the zeros of zero), or no such builtin */
static bool big_bit_value(BuiltinId id, const BigInteger &x, uint32_t width,
                          BigInteger &made)
{
    BigInteger inverse = x.complement().wrapped(width, false);
    uint32_t leading = width - static_cast<uint32_t>(x.bits());
    uint32_t leading_ones = width - static_cast<uint32_t>(inverse.bits());
    switch (id) {
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
        made = number(set_bits(x));
        return true;
    case BuiltinId::StdcCountZeros:
        made = number(width - set_bits(x));
        return true;
    case BuiltinId::Clzg:
        if (x.is_zero())
            return false;
        made = number(leading);
        return true;
    case BuiltinId::StdcLeadingZeros:
        made = number(leading);
        return true;
    case BuiltinId::StdcLeadingOnes:
        made = number(leading_ones);
        return true;
    case BuiltinId::Ctzg:
        if (x.is_zero())
            return false;
        made = number(trailing_zeros(x, width));
        return true;
    case BuiltinId::StdcTrailingZeros:
        made = number(trailing_zeros(x, width));
        return true;
    case BuiltinId::StdcTrailingOnes:
        made = number(trailing_zeros(inverse, width));
        return true;
    /* ([stdbit.h.syn]: 0 where there is none, else counted from 1) */
    case BuiltinId::StdcFirstLeadingZero:
        made = number(0);
        if (!inverse.is_zero())
            made = number(leading_ones + 1);
        return true;
    case BuiltinId::StdcFirstLeadingOne:
        made = number(0);
        if (!x.is_zero())
            made = number(leading + 1);
        return true;
    case BuiltinId::StdcFirstTrailingZero:
        made = number(0);
        if (!inverse.is_zero())
            made = number(trailing_zeros(inverse, width) + 1);
        return true;
    case BuiltinId::StdcFirstTrailingOne:
        made = number(0);
        if (!x.is_zero())
            made = number(trailing_zeros(x, width) + 1);
        return true;
    case BuiltinId::StdcBitWidth:
        made = number(x.bits());
        return true;
    case BuiltinId::StdcHasSingleBit:
        made = number(static_cast<uint64_t>(set_bits(x) == 1));
        return true;
    case BuiltinId::StdcBitFloor:
        made = number(0);
        if (!x.is_zero())
            made = BigInteger::power_of_two(x.bits() - 1);
        return true;
    case BuiltinId::StdcBitCeil:
        made = number(1);
        if (x.bits() > 1)
            made = BigInteger::power_of_two(x.minus(number(1)).bits());
        return true;
    case BuiltinId::Bswapg:
        made = reversed(x, width, 8);
        return true;
    case BuiltinId::Bitreverseg:
        made = reversed(x, width, 1);
        return true;
    default:
        return false;
    }
}

Evaluated Evaluator::big_arithmetic(Expression call, BuiltinId id)
{
    std::array<BigInteger, 2> operands;
    uint32_t count = 0;
    for (Expression argument : call.arguments()) {
        Type type = argument.type();
        if (count == operands.size() ||
            (!type.is_integral() && !type.is_enumeration()))
            return unsupported(call, "the constant evaluation of this builtin");
        Evaluated operand = prvalue(argument);
        if (!operand)
            return operand;
        operands[count++] =
            context.big_integer_of(held(operand, type), type.representation());
    }
    uint32_t width =
        context.width((*call.arguments().begin()).type().representation());
    BigInteger x = operands[0].wrapped(width, false);
    BigInteger made;
    bool known = true;
    switch (id) {
    case BuiltinId::RotateLeft:
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight: {
        /* (a negative count the other way: congruent to it) */
        BigInteger by = operands[1].divided(number(width), true);
        if (by.is_negative())
            by = by.plus(number(width));
        uint64_t left = by.word(0);
        if (id == BuiltinId::RotateRight || id == BuiltinId::StdcRotateRight)
            left = (width - left) % width;
        made = x.shifted_left(left).combined(BinaryOperator::BitOr,
                                             x.shifted_right(width - left));
        break;
    }
    default:
        known = big_bit_value(id, x, width, made);
        break;
    }
    /* (__builtin_clzg's and __builtin_ctzg's value of zero) */
    if (!known && count == 2 && x.is_zero())
        made = operands[1].copy();
    else if (!known)
        return violated(Violation::None, call);
    return valued(context.kept_big_integer(made, call.type().representation()));
}

} // namespace cplusplus::sema

} // extern "C++"
