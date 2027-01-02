/*
 * builtin-code.cpp: the code of the builtins that are operations of their own (include/codegen/builtin-code.h).
 */
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <optional>
#include <utility>

#include "common/int128.h"
#include "codegen/builtin-code.h"

import vir;

namespace codegen::gen
{

static uint32_t scalar_bits(Scalar s)
{
    return scalar_size(s) * 8;
}

Value BuiltinCode::word(uint64_t value)
{
    return b.integer(vir::Type::I64, static_cast<int64_t>(value));
}

Value BuiltinCode::op(Binary o, Value x, Value y)
{
    return b.binary(o, x, y, false, false);
}

Value BuiltinCode::test(Compare c, Value x, Value y)
{
    return b.convert(b.compare(c, x, y, false), Scalar::U32, Scalar::I64);
}

/* `yes` where the i64 `condition` is 1, `no` where it is 0 */
Value BuiltinCode::chosen(Value condition, Value yes, Value no)
{
    Value mask = op(Binary::Sub, word(0), condition);
    Value kept = op(Binary::And, yes, mask);
    Value other = op(Binary::And, no, op(Binary::Xor, mask, word(~0ULL)));
    return op(Binary::Or, kept, other);
}

/* the leading or trailing zeros of an i64, 64 of zero.  x86-64's bsr and
   bsf leave zero undefined: count with one bit set at the far end, then add
   the zero case */
Value BuiltinCode::count_zeros(vir::Op bit, Value of)
{
    if (!x86)
        return b.bits(bit, of);
    uint64_t end = 1;
    if (bit == vir::Op::Ctz)
        end = uint64_t{1} << 63;
    Value counted =
        b.bits(bit, op(Binary::Or, of, word(end)), vir::VirInsnFlagNz);
    return op(Binary::Add, counted, test(Compare::Eq, of, word(0)));
}

/* (computed in 64 bits, the operand zero-extended) */
Value BuiltinCode::bits(BitOperation id, BuiltinOperand of, Scalar to)
{
    /* the operation of the operand's own width, undefined of zero */
    uint32_t width = scalar_bits(of.scalar);
    if (of.width)
        width = of.width;
    if (width == 32 || width == 64) {
        std::optional<vir::Op> direct;
        if (id == BitOperation::Clz)
            direct = vir::Op::Clz;
        else if (id == BitOperation::Ctz)
            direct = vir::Op::Ctz;
        if (direct)
            return b.convert(b.bits(*direct, of.value, vir::VirInsnFlagNz),
                             of.scalar, to);
        /* (arm64's are defined of zero: the width) */
        if (!x86 && id == BitOperation::ClzOrWidth)
            return b.convert(b.bits(vir::Op::Clz, of.value), of.scalar, to);
        if (!x86 && id == BitOperation::CtzOrWidth)
            return b.convert(b.bits(vir::Op::Ctz, of.value), of.scalar, to);
        if (id == BitOperation::Bswap)
            return b.bits(vir::Op::Bswap, of.value);
        if (id == BitOperation::Popcount)
            return b.convert(b.bits(vir::Op::Popcnt, of.value), of.scalar, to);
    }
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    Value x = op(Binary::And, b.convert(of.value, of.scalar, Scalar::I64),
                 word(mask));
    auto leading = [&](Value y) {
        return op(Binary::Sub, count_zeros(vir::Op::Clz, y), word(64 - width));
    };
    auto trailing = [&](Value y) {
        if (width < 64)
            y = op(Binary::Or, y, word(uint64_t{1} << width));
        return count_zeros(vir::Op::Ctz, y);
    };
    Value made;
    switch (id) {
    case BitOperation::Popcount:
        made = b.bits(vir::Op::Popcnt, x);
        break;
    case BitOperation::Parity:
        made = op(Binary::And, b.bits(vir::Op::Popcnt, x), word(1));
        break;
    case BitOperation::Clz:
    case BitOperation::ClzOrWidth:
        made = leading(x);
        break;
    case BitOperation::Ctz:
    case BitOperation::CtzOrWidth:
        made = trailing(x);
        break;
    /* one more than the index of the lowest one, 0 for none */
    case BitOperation::Ffs:
        made = chosen(test(Compare::Eq, x, word(0)), word(0),
                      op(Binary::Add, trailing(x), word(1)));
        break;
    /* the bits after the sign that are the same as it */
    case BitOperation::Clrsb: {
        /* (arm64's of an unsigned operand: its top bit is the sign as well) */
        Scalar from = Scalar::I64;
        if (width == 32)
            from = Scalar::I32;
        Value value = b.convert(of.value, from, Scalar::I64);
        Value sign = b.binary(Binary::Shr, value, word(63), true, false);
        Value folded = op(Binary::Xor, value, sign);
        made = op(Binary::Sub, leading(folded), word(1));
        break;
    }
    case BitOperation::Bswap:
    case BitOperation::Bitreverse: {
        made = x;
        if (id == BitOperation::Bitreverse) {
            /* neighbouring bits, pairs and nibbles swapped, then bytes */
            static constexpr std::array<uint64_t, 3> groups = {
                0x5555555555555555, 0x3333333333333333, 0x0f0f0f0f0f0f0f0f};
            uint64_t shift = 1;
            for (uint64_t group : groups) {
                Value high = op(Binary::And, op(Binary::Shr, made, word(shift)),
                                word(group));
                Value low = op(Binary::Shl, op(Binary::And, made, word(group)),
                               word(shift));
                made = op(Binary::Or, high, low);
                shift *= 2;
            }
        }
        made = op(Binary::Shr, b.bits(vir::Op::Bswap, made), word(64 - width));
        break;
    }
    }
    return b.convert(made, Scalar::I64, to);
}

Value BuiltinCode::bits_or(BitOperation id, BuiltinOperand of, Value of_zero,
                           Scalar to)
{
    Value counted = b.convert(bits(id, of, to), to, Scalar::I64);
    Value zero =
        test(Compare::Eq, b.convert(of.value, of.scalar, Scalar::I64), word(0));
    Value made = chosen(zero, b.convert(of_zero, to, Scalar::I64), counted);
    return b.convert(made, Scalar::I64, to);
}

/* the count modulo the width */
Value BuiltinCode::rotate(BuiltinOperand of, BuiltinOperand count, bool right)
{
    if (of.width) {
        /* (of its own width: both shifts in 64 bits) */
        Value x = op(Binary::And, b.convert(of.value, of.scalar, Scalar::I64),
                     word(~uint64_t{0} >> (64 - of.width)));
        /* (the count modulo the width, a negative one turning the other
           way) */
        bool negative = scalar_is_signed(count.scalar);
        Value by = b.binary(Binary::Rem,
                            b.convert(count.value, count.scalar, Scalar::I64),
                            word(of.width), negative, false);
        if (negative)
            by = op(Binary::Rem, op(Binary::Add, by, word(of.width)),
                    word(of.width));
        Value back = op(Binary::Sub, word(of.width), by);
        if (right)
            std::swap(by, back);
        Value turned =
            op(Binary::Or, op(Binary::Shl, x, by), op(Binary::Shr, x, back));
        return b.convert(turned, Scalar::I64, of.scalar);
    }
    vir::Type type = scalar_type(of.scalar);
    Value mask = b.integer(type, int64_t{scalar_bits(of.scalar)} - 1);
    Value by = b.convert(count.value, count.scalar, of.scalar);
    Value left = op(Binary::And, by, mask);
    Value back = op(Binary::And, op(Binary::Sub, b.integer(type, 0), by), mask);
    if (right)
        std::swap(left, back);
    Value high = op(Binary::Shl, of.value, left);
    Value low = op(Binary::Shr, of.value, back);
    Value turned = op(Binary::Or, high, low);
    if (scalar_bits(of.scalar) < 32)
        return b.convert(turned, Scalar::I32, of.scalar);
    return turned;
}

Value BuiltinCode::overflow(Binary o, BuiltinOperand x, BuiltinOperand y,
                            Value at, Scalar to)
{
    /* [impl.clang] a bool holds one bit: the 64-bit result's lowest, the
       others an overflow */
    if (to == Scalar::Bool) {
        Value whole{};
        Value over = b.mixed_overflow(
            o,
            {.value = b.convert(x.value, x.scalar, Scalar::I64),
             .is_signed = scalar_is_signed(x.scalar)},
            {.value = b.convert(y.value, y.scalar, Scalar::I64),
             .is_signed = scalar_is_signed(y.scalar)},
            Scalar::U64, whole);
        Value low = op(Binary::And, whole, word(1));
        b.store({.address = at, .scalar = to, .align = 1},
                b.convert(low, Scalar::I64, to));
        return op(Binary::Or, over, b.compare(Compare::Ne, whole, low, false));
    }
    bool to_signed = scalar_is_signed(to);
    bool x_signed = scalar_is_signed(x.scalar);
    bool y_signed = scalar_is_signed(y.scalar);
    bool same = x_signed == y_signed && x_signed == to_signed;
    bool narrow = scalar_bits(x.scalar) <= 32 && scalar_bits(y.scalar) <= 32;
    uint32_t bytes = scalar_size(to);
    Place result = {.address = at, .scalar = to, .align = bytes};
    Value left = b.convert(x.value, x.scalar, Scalar::I64);
    Value right = b.convert(y.value, y.scalar, Scalar::I64);
    if (!same && !narrow) {
        Value stored{};
        Value over = b.mixed_overflow(o, {.value = left, .is_signed = x_signed},
                                      {.value = right, .is_signed = y_signed},
                                      to, stored);
        b.store(result, b.convert(stored, Scalar::I64, to));
        return over;
    }
    Value exact = op(o, left, right);
    Value over = b.integer(vir::Type::I32, 0);
    /* whether `exact` is read as a signed number: a sum or difference of
       narrow unsigned operands is, which 64 bits hold */
    bool exact_signed = to_signed;
    if (narrow) {
        exact_signed = x_signed || y_signed || o != Binary::Mul;
    } else if (o == Binary::Mul) {
        /* the 64-bit operation's own overflow */
        Value high = b.multiply_high(left, right, to_signed);
        Value expected = word(0);
        if (to_signed)
            expected = b.binary(Binary::Shr, exact, word(63), true, false);
        over = b.compare(Compare::Ne, high, expected, false);
    } else if (!to_signed && o == Binary::Add) {
        over = b.compare(Compare::Lt, exact, left, false);
    } else if (!to_signed) {
        over = b.compare(Compare::Lt, left, right, false);
    } else {
        Value other = right;
        if (o == Binary::Add)
            other = op(Binary::Xor, right, exact);
        else
            other = op(Binary::Xor, left, right);
        Value flipped = op(Binary::And, op(Binary::Xor, left, exact), other);
        over = b.compare(Compare::Lt, flipped, word(0), true);
    }
    /* then whether the result's type holds it */
    if (bytes < 8) {
        Value back =
            b.convert(b.convert(exact, Scalar::I64, to), to, Scalar::I64);
        over = op(Binary::Or, over, b.compare(Compare::Ne, back, exact, false));
    }
    if (exact_signed != to_signed)
        over =
            op(Binary::Or, over, b.compare(Compare::Lt, exact, word(0), true));
    b.store(result, b.convert(exact, Scalar::I64, to));
    return over;
}

Value BuiltinCode::carry(bool subtract, BuiltinOperand x, Value y,
                         Value carried, Value at)
{
    Scalar type = x.scalar;
    Binary step = Binary::Add;
    if (subtract)
        step = Binary::Sub;
    auto truncated = [&](Value v) {
        if (scalar_bits(type) >= 32)
            return v;
        return b.convert(v, Scalar::U32, type);
    };
    Value first = truncated(op(step, x.value, y));
    Value made = truncated(op(step, first, carried));
    Value over;
    Value over_again;
    if (subtract) {
        over = b.compare(Compare::Lt, x.value, y, false);
        over_again = b.compare(Compare::Lt, first, carried, false);
    } else {
        over = b.compare(Compare::Lt, first, x.value, false);
        over_again = b.compare(Compare::Lt, made, first, false);
    }
    b.store({.address = at, .scalar = type, .align = scalar_size(type)},
            b.convert(op(Binary::Or, over, over_again), Scalar::U32, type));
    return made;
}

FloatingFormat floating_format(Scalar of)
{
    if (of == Scalar::F64)
        return {};
    return {.type = vir::Type::I32,
            .sign = uint64_t{1} << 31,
            .infinity = 0x7f800000,
            .quiet = uint64_t{1} << 22,
            .least_normal = uint64_t{1} << 23};
}

/* `classes`: LLVM's, as __builtin_isfpclass's mask has them */
Value BuiltinCode::classification(NumberClass which, BuiltinOperand of,
                                  uint64_t classes)
{
    FloatingFormat format = floating_format(of.scalar);
    auto number = [&](uint64_t v) {
        return b.integer(format.type, static_cast<int64_t>(v));
    };
    Value pattern = b.bitcast(of.value, format.type);
    if (which == NumberClass::Negative)
        return b.compare(Compare::Lt, pattern, number(0), true);
    Value magnitude = op(Binary::And, pattern, number(format.sign - 1));
    /* whether first <= magnitude < last */
    auto within = [&](uint64_t first, uint64_t last) {
        return b.compare(Compare::Lt, op(Binary::Sub, magnitude, number(first)),
                         number(last - first), false);
    };
    switch (which) {
    case NumberClass::Nan:
        return b.compare(Compare::Gt, magnitude, number(format.infinity),
                         false);
    case NumberClass::Infinite:
        return b.compare(Compare::Eq, magnitude, number(format.infinity),
                         false);
    case NumberClass::Finite:
        return b.compare(Compare::Lt, magnitude, number(format.infinity),
                         false);
    case NumberClass::Zero:
        return b.compare(Compare::Eq, magnitude, number(0), false);
    case NumberClass::Normal:
        return within(format.least_normal, format.infinity);
    case NumberClass::Subnormal:
        return within(1, format.least_normal);
    case NumberClass::Signaling:
        return within(format.infinity + 1, format.infinity | format.quiet);
    case NumberClass::InfiniteSign: {
        Value positive =
            b.compare(Compare::Eq, pattern, number(format.infinity), false);
        Value negative = b.compare(
            Compare::Eq, pattern, number(format.infinity | format.sign), false);
        return op(Binary::Sub, positive, negative);
    }
    default:
        break;
    }
    /* 1 a signaling NaN, 2 a quiet one; then of a negative number 4
       infinite, 8 normal, 16 subnormal, 32 zero, and of a positive one 64
       zero, 128 subnormal, 256 normal, 512 infinite */
    struct Class {
        uint64_t negative = 0, positive = 0;
        uint64_t first = 0, last = 0;
    };
    const std::array<Class, 6> ranges = {
        {{.negative = 1,
          .positive = 1,
          .first = format.infinity + 1,
          .last = format.infinity | format.quiet},
         {.negative = 2,
          .positive = 2,
          .first = format.infinity | format.quiet,
          .last = format.sign},
         {.negative = 4,
          .positive = 512,
          .first = format.infinity,
          .last = format.infinity + 1},
         {.negative = 8,
          .positive = 256,
          .first = format.least_normal,
          .last = format.infinity},
         {.negative = 16,
          .positive = 128,
          .first = 1,
          .last = format.least_normal},
         {.negative = 32, .positive = 64, .first = 0, .last = 1}}};
    Value made = b.integer(vir::Type::I32, 0);
    for (const Class &range : ranges) {
        bool negative = (classes & range.negative) != 0;
        bool positive = (classes & range.positive) != 0;
        if (!negative && !positive)
            continue;
        Value in = within(range.first, range.last);
        if (negative != positive) {
            Compare sign = Compare::Lt;
            if (positive)
                sign = Compare::Ge;
            in = op(Binary::And, in, b.compare(sign, pattern, number(0), true));
        }
        made = op(Binary::Or, made, in);
    }
    return made;
}

/* [impl.clang]: the magnitude of `x`, the sign of `sign` */
Value BuiltinCode::copy_sign(BuiltinOperand x, BuiltinOperand sign)
{
    FloatingFormat format = floating_format(x.scalar);
    auto number = [&](uint64_t v) {
        return b.integer(format.type, static_cast<int64_t>(v));
    };
    Value magnitude = op(Binary::And, b.bitcast(x.value, format.type),
                         number(format.sign - 1));
    Value taken = op(Binary::And, b.bitcast(sign.value, format.type),
                     number(format.sign));
    return b.bitcast(op(Binary::Or, magnitude, taken), scalar_type(x.scalar));
}

/* __builtin_fpclassify's answers, for a NaN, an infinity, a normal and a
   subnormal number and zero */
Value BuiltinCode::classify(const std::array<Value, 5> &answers,
                            BuiltinOperand of)
{
    static constexpr std::array classes = {
        NumberClass::Nan, NumberClass::Infinite, NumberClass::Normal,
        NumberClass::Subnormal};
    Value made = b.convert(answers[4], Scalar::I32, Scalar::I64);
    for (uint32_t i = 0; i < classes.size(); i++) {
        Value is = b.convert(classification(classes[i], of, 0), Scalar::U32,
                             Scalar::I64);
        made =
            chosen(is, b.convert(answers[i], Scalar::I32, Scalar::I64), made);
    }
    return b.convert(made, Scalar::I64, Scalar::I32);
}

/* C11 7.12.14: false of an unordered pair */
Value BuiltinCode::less_or_greater(Value x, Value y)
{
    return b.compare_order(FunctionBuilder::Order::LessOrGreater, x, y);
}

Value BuiltinCode::unordered(Value x, Value y)
{
    return b.compare_order(FunctionBuilder::Order::Unordered, x, y);
}

Value BuiltinCode::alignment(Alignment how, BuiltinOperand of,
                             BuiltinOperand boundary)
{
    bool pointer = of.scalar == Scalar::Ptr;
    Value value;
    if (pointer)
        value = b.difference(of.value, b.integer(vir::Type::Ptr, 0));
    else
        value = b.convert(of.value, of.scalar, Scalar::I64);
    Value mask =
        op(Binary::Sub, b.convert(boundary.value, boundary.scalar, Scalar::I64),
           word(1));
    if (how == Alignment::Is)
        return b.compare(Compare::Eq, op(Binary::And, value, mask), word(0),
                         false);
    /* the distance to move: -value & mask up, -(value & mask) down */
    Value move;
    if (how == Alignment::Up)
        move = op(Binary::And, op(Binary::Sub, word(0), value), mask);
    else
        move = op(Binary::Sub, word(0), op(Binary::And, value, mask));
    if (pointer)
        return b.offset(of.value, move);
    return b.convert(op(Binary::Add, value, move), Scalar::I64, of.scalar);
}

/* ---------------- 128 bits ---------------- */

Value TwoWords::test(Compare c, Value x, Value y)
{
    return b.convert(b.compare(c, x, y, false), Scalar::U32, Scalar::U64);
}

Value TwoWords::chosen(Value condition, Value yes, Value no)
{
    Value mask = op(Binary::Sub, word(0), condition);
    return op(Binary::Xor, no, op(Binary::And, op(Binary::Xor, yes, no), mask));
}

Value TwoWords::of_word(BitOperation id, Value x)
{
    const BuiltinOperand of = {.value = x, .scalar = Scalar::U64};
    if (id == BitOperation::Bswap || id == BitOperation::Bitreverse)
        return code.bits(id, of, Scalar::U64);
    return b.convert(code.bits(id, of, Scalar::I32), Scalar::I32, Scalar::I64);
}

Value TwoWords::ones(WordPair x)
{
    return op(Binary::Add, of_word(BitOperation::Popcount, x.low),
              of_word(BitOperation::Popcount, x.high));
}

Value TwoWords::leading(WordPair x)
{
    Value high = of_word(BitOperation::ClzOrWidth, x.high);
    Value low = of_word(BitOperation::ClzOrWidth, x.low);
    return chosen(nonzero(x.high), high, op(Binary::Add, low, word(64)));
}

Value TwoWords::trailing(WordPair x)
{
    Value low = of_word(BitOperation::CtzOrWidth, x.low);
    Value high = of_word(BitOperation::CtzOrWidth, x.high);
    return chosen(nonzero(x.low), low, op(Binary::Add, high, word(64)));
}

Value TwoWords::residue(WordPair count, bool is_signed, uint32_t width)
{
    Value negative = word(0);
    if (is_signed)
        negative = op(Binary::Shr, count.high, word(63));
    WordPair magnitude = negated_where(count, negative);
    /* (of two words: the high one's residue times 2^64's) */
    Value by = word(width);
    Value radix =
        word(static_cast<uint64_t>((common::UInt128{1} << 64) % width));
    Value high = op(Binary::Mul, op(Binary::Rem, magnitude.high, by), radix);
    Value rest =
        op(Binary::Rem,
           op(Binary::Add, high, op(Binary::Rem, magnitude.low, by)), by);
    return chosen(negative, op(Binary::Rem, op(Binary::Sub, by, rest), by),
                  rest);
}

WordPair TwoWords::shifted_down(WordPair x, uint32_t n)
{
    if (n == 0)
        return x;
    return {.low = op(Binary::Or, op(Binary::Shr, x.low, word(n)),
                      op(Binary::Shl, x.high, word(64 - n))),
            .high = op(Binary::Shr, x.high, word(n))};
}

WordPair TwoWords::add(WordPair x, WordPair y)
{
    Value low = op(Binary::Add, x.low, y.low);
    Value carry = test(Compare::Lt, low, x.low);
    return {.low = low,
            .high = op(Binary::Add, op(Binary::Add, x.high, y.high), carry)};
}

WordPair TwoWords::subtract(WordPair x, WordPair y)
{
    Value borrow = test(Compare::Lt, x.low, y.low);
    return {.low = op(Binary::Sub, x.low, y.low),
            .high = op(Binary::Sub, op(Binary::Sub, x.high, y.high), borrow)};
}

WordPair TwoWords::negated_where(WordPair x, Value condition)
{
    WordPair made = subtract({.low = word(0), .high = word(0)}, x);
    return {.low = chosen(condition, made.low, x.low),
            .high = chosen(condition, made.high, x.high)};
}

Value TwoWords::below(WordPair x, WordPair y)
{
    return op(Binary::Or, test(Compare::Lt, x.high, y.high),
              op(Binary::And, test(Compare::Eq, x.high, y.high),
                 test(Compare::Lt, x.low, y.low)));
}

TwoWords::Exact TwoWords::exact_product(WordPair left, WordPair right,
                                        std::array<Value, 2> negative)
{
    Exact made;
    made.sign = op(Binary::Xor, negative[0], negative[1]);
    Value low = op(Binary::Mul, left.low, right.low);
    Value top = b.multiply_high(left.low, right.low, false);
    Value first = op(Binary::Add, top, op(Binary::Mul, left.low, right.high));
    Value high = op(Binary::Add, first, op(Binary::Mul, left.high, right.low));
    made.magnitude = {.low = low, .high = high};
    /* (a part of the product above bit 127) */
    made.carried = op(Binary::And, nonzero(left.high), nonzero(right.high));
    made.carried = op(Binary::Or, made.carried,
                      nonzero(b.multiply_high(left.low, right.high, false)));
    made.carried = op(Binary::Or, made.carried,
                      nonzero(b.multiply_high(left.high, right.low, false)));
    made.carried = op(Binary::Or, made.carried, test(Compare::Lt, first, top));
    made.carried = op(Binary::Or, made.carried, test(Compare::Lt, high, first));
    return made;
}

TwoWords::Exact TwoWords::exact_sum(bool subtracts, WordPair left,
                                    WordPair right,
                                    std::array<Value, 2> negative)
{
    Exact made;
    Value other = negative[1];
    if (subtracts)
        other = op(Binary::Xor, other, word(1));
    Value same = test(Compare::Eq, negative[0], other);
    WordPair sum = add(left, right);
    Value smaller = below(left, right);
    WordPair there = subtract(right, left);
    WordPair here = subtract(left, right);
    WordPair apart = {.low = chosen(smaller, there.low, here.low),
                      .high = chosen(smaller, there.high, here.high)};
    made.magnitude = {.low = chosen(same, sum.low, apart.low),
                      .high = chosen(same, sum.high, apart.high)};
    made.carried = op(Binary::And, same, below(sum, left));
    made.sign = chosen(same, negative[0], chosen(smaller, other, negative[0]));
    return made;
}

/* each operand as sign and magnitude */
Value TwoWords::overflow(Binary o, Operand x, Operand y, uint32_t width,
                         bool is_signed, WordPair &made)
{
    const std::array<Operand, 2> given = {x, y};
    std::array<Value, 2> negative;
    std::array<WordPair, 2> magnitude;
    for (uint32_t i = 0; i < 2; i++) {
        negative[i] = word(0);
        if (given[i].is_signed)
            negative[i] = op(Binary::Shr, given[i].words.high, word(63));
        magnitude[i] = negated_where(given[i].words, negative[i]);
    }
    Exact exact;
    if (o == Binary::Mul)
        exact = exact_product(magnitude[0], magnitude[1], negative);
    else
        exact =
            exact_sum(o == Binary::Sub, magnitude[0], magnitude[1], negative);
    /* a zero is no negative one */
    Value sign = op(
        Binary::And, exact.sign,
        op(Binary::Or, exact.carried,
           nonzero(op(Binary::Or, exact.magnitude.low, exact.magnitude.high))));
    /* the largest magnitude the result's type holds, of each sign */
    common::UInt128 most = ~common::UInt128{0} >> (128 - width);
    common::UInt128 least = 0;
    if (is_signed) {
        most >>= 1;
        least = most + 1;
    }
    WordPair positive_limit = constant(static_cast<uint64_t>(most),
                                       static_cast<uint64_t>(most >> 64));
    WordPair negative_limit = constant(static_cast<uint64_t>(least),
                                       static_cast<uint64_t>(least >> 64));
    WordPair limit = {
        .low = chosen(sign, negative_limit.low, positive_limit.low),
        .high = chosen(sign, negative_limit.high, positive_limit.high)};
    Value over = op(Binary::Or, exact.carried, below(limit, exact.magnitude));
    made = negated_where(exact.magnitude, sign);
    /* (a bool's is the lowest bit) */
    if (width == 1 && !is_signed)
        made = {.low = op(Binary::And, made.low, word(1)), .high = word(0)};
    return over;
}

} // namespace codegen::gen
