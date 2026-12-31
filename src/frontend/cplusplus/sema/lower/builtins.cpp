/*
 * builtins.cpp: [impl.clang] the calls of the builtins that are operations
 * of their own, not of the C library's functions: their code
 * (builtin-code.h) and what of the function each needs.
 */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Place;
using codegen::gen::Scalar;
using codegen::gen::Value;

static uint32_t scalar_bits(Scalar s)
{
    return codegen::gen::scalar_size(s) * 8;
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
Value BuiltinCode::bits(BuiltinId id, BuiltinOperand of, Scalar to)
{
    /* the operation of the operand's own width, undefined of zero */
    uint32_t width = scalar_bits(of.scalar);
    if (of.width)
        width = of.width;
    if (width == 32 || width == 64) {
        Optional<vir::Op> direct;
        if (id == BuiltinId::Clz)
            direct = vir::Op::Clz;
        else if (id == BuiltinId::Ctz)
            direct = vir::Op::Ctz;
        if (direct)
            return b.convert(b.bits(*direct, of.value, vir::VirInsnFlagNz),
                             of.scalar, to);
        /* (arm64's are defined of zero: the width) */
        if (!x86 && id == BuiltinId::StdcLeadingZeros)
            return b.convert(b.bits(vir::Op::Clz, of.value), of.scalar, to);
        if (!x86 && id == BuiltinId::StdcTrailingZeros)
            return b.convert(b.bits(vir::Op::Ctz, of.value), of.scalar, to);
        if (id == BuiltinId::Bswap || id == BuiltinId::Bswapg)
            return b.bits(vir::Op::Bswap, of.value);
        if (id == BuiltinId::Popcount || id == BuiltinId::Popcountg ||
            id == BuiltinId::StdcCountOnes)
            return b.convert(b.bits(vir::Op::Popcnt, of.value), of.scalar, to);
    }
    uint64_t mask = ~uint64_t{0} >> (64 - width);
    Value x = op(Binary::And, b.convert(of.value, of.scalar, Scalar::I64),
                 word(mask));
    Value inverted = x;
    switch (id) {
    case BuiltinId::StdcCountZeros:
    case BuiltinId::StdcLeadingOnes:
    case BuiltinId::StdcTrailingOnes:
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstTrailingZero:
        inverted = op(Binary::Xor, x, word(mask));
        break;
    default:
        break;
    }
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
    case BuiltinId::Popcount:
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
    case BuiltinId::StdcCountZeros:
        made = b.bits(vir::Op::Popcnt, inverted);
        break;
    case BuiltinId::Parity:
        made = op(Binary::And, b.bits(vir::Op::Popcnt, x), word(1));
        break;
    case BuiltinId::StdcHasSingleBit:
        made = test(Compare::Eq, b.bits(vir::Op::Popcnt, x), word(1));
        break;
    case BuiltinId::Clz:
    case BuiltinId::Clzg:
    case BuiltinId::StdcLeadingZeros:
    case BuiltinId::StdcLeadingOnes:
        made = leading(inverted);
        break;
    case BuiltinId::Ctz:
    case BuiltinId::Ctzg:
    case BuiltinId::StdcTrailingZeros:
    case BuiltinId::StdcTrailingOnes:
        made = trailing(inverted);
        break;
    /* one more than the index of the first such bit, 0 for none */
    case BuiltinId::Ffs:
    case BuiltinId::StdcFirstTrailingOne:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcFirstLeadingZero: {
        bool from_top = id == BuiltinId::StdcFirstLeadingOne ||
                        id == BuiltinId::StdcFirstLeadingZero;
        if (from_top)
            made = leading(inverted);
        else
            made = trailing(inverted);
        made = chosen(test(Compare::Eq, inverted, word(0)), word(0),
                      op(Binary::Add, made, word(1)));
        break;
    }
    case BuiltinId::StdcBitWidth:
        made = op(Binary::Sub, word(width), leading(x));
        break;
    /* the bits after the sign that are the same as it */
    case BuiltinId::Clrsb: {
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
    case BuiltinId::Bswap:
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverse:
    case BuiltinId::Bitreverseg: {
        made = x;
        if (id == BuiltinId::Bitreverse || id == BuiltinId::Bitreverseg) {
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
    case BuiltinId::StdcBitCeil: {
        /* (shifted twice: past the width it is 0) */
        Value below = op(Binary::Or, op(Binary::Sub, x, word(1)), word(1));
        Value top = op(Binary::Sub, word(63), count_zeros(vir::Op::Clz, below));
        Value power = op(Binary::Shl, op(Binary::Shl, word(1), top), word(1));
        made = chosen(test(Compare::Le, x, word(1)), word(1), power);
        break;
    }
    case BuiltinId::StdcBitFloor: {
        Value top = op(Binary::And,
                       op(Binary::Sub, word(63), count_zeros(vir::Op::Clz, x)),
                       word(63));
        made = chosen(test(Compare::Eq, x, word(0)), word(0),
                      op(Binary::Shl, word(1), top));
        break;
    }
    default:
        VBUG("no operation of bits");
    }
    return b.convert(made, Scalar::I64, to);
}

Value BuiltinCode::bits_or(BuiltinId id, BuiltinOperand of, Value of_zero,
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
        bool negative = codegen::gen::scalar_is_signed(count.scalar);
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
    vir::Type type = codegen::gen::scalar_type(of.scalar);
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
             .is_signed = codegen::gen::scalar_is_signed(x.scalar)},
            {.value = b.convert(y.value, y.scalar, Scalar::I64),
             .is_signed = codegen::gen::scalar_is_signed(y.scalar)},
            Scalar::U64, whole);
        Value low = op(Binary::And, whole, word(1));
        b.store({.address = at, .scalar = to, .align = 1},
                b.convert(low, Scalar::I64, to));
        return op(Binary::Or, over, b.compare(Compare::Ne, whole, low, false));
    }
    bool to_signed = codegen::gen::scalar_is_signed(to);
    bool x_signed = codegen::gen::scalar_is_signed(x.scalar);
    bool y_signed = codegen::gen::scalar_is_signed(y.scalar);
    bool same = x_signed == y_signed && x_signed == to_signed;
    bool narrow = scalar_bits(x.scalar) <= 32 && scalar_bits(y.scalar) <= 32;
    uint32_t bytes = codegen::gen::scalar_size(to);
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
    b.store({.address = at,
             .scalar = type,
             .align = codegen::gen::scalar_size(type)},
            b.convert(op(Binary::Or, over, over_again), Scalar::U32, type));
    return made;
}

/* [basic.fundamental]/12's formats, by their bits: IEC 60559's binary32 and
   binary64 */
struct FloatingFormat {
    vir::Type type = vir::Type::I64;
    uint64_t sign = uint64_t{1} << 63;
    uint64_t infinity = 0x7ff0000000000000;
    uint64_t quiet = uint64_t{1} << 51;
    uint64_t least_normal = uint64_t{1} << 52;
};

static FloatingFormat floating_format(Scalar of)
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
Value BuiltinCode::classification(BuiltinId id, BuiltinOperand of,
                                  uint64_t classes)
{
    FloatingFormat format = floating_format(of.scalar);
    auto number = [&](uint64_t v) {
        return b.integer(format.type, static_cast<int64_t>(v));
    };
    Value pattern = b.bitcast(of.value, format.type);
    if (id == BuiltinId::Signbit)
        return b.compare(Compare::Lt, pattern, number(0), true);
    Value magnitude = op(Binary::And, pattern, number(format.sign - 1));
    /* whether first <= magnitude < last */
    auto within = [&](uint64_t first, uint64_t last) {
        return b.compare(Compare::Lt, op(Binary::Sub, magnitude, number(first)),
                         number(last - first), false);
    };
    switch (id) {
    case BuiltinId::IsNan:
        return b.compare(Compare::Gt, magnitude, number(format.infinity),
                         false);
    case BuiltinId::IsInf:
        return b.compare(Compare::Eq, magnitude, number(format.infinity),
                         false);
    case BuiltinId::IsFinite:
        return b.compare(Compare::Lt, magnitude, number(format.infinity),
                         false);
    case BuiltinId::IsZero:
        return b.compare(Compare::Eq, magnitude, number(0), false);
    case BuiltinId::IsNormal:
        return within(format.least_normal, format.infinity);
    case BuiltinId::IsSubnormal:
        return within(1, format.least_normal);
    case BuiltinId::IsSignaling:
        return within(format.infinity + 1, format.infinity | format.quiet);
    case BuiltinId::IsInfSign: {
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
    return b.bitcast(op(Binary::Or, magnitude, taken),
                     codegen::gen::scalar_type(x.scalar));
}

/* __builtin_fpclassify's answers, for a NaN, an infinity, a normal and a
   subnormal number and zero */
Value BuiltinCode::classify(const ScratchFrame<Value> &answers,
                            BuiltinOperand of)
{
    static constexpr std::array classes = {BuiltinId::IsNan, BuiltinId::IsInf,
                                           BuiltinId::IsNormal,
                                           BuiltinId::IsSubnormal};
    Value made = b.convert(answers[4], Scalar::I32, Scalar::I64);
    for (uint32_t i = 0; i < classes.size(); i++) {
        Value is = b.convert(classification(classes[i], of, 0), Scalar::U32,
                             Scalar::I64);
        made =
            chosen(is, b.convert(answers[i], Scalar::I32, Scalar::I64), made);
    }
    return b.convert(made, Scalar::I64, Scalar::I32);
}

/* C11 7.12.14: false of an unordered pair, but isunordered */
Value BuiltinCode::comparison(BuiltinId id, Value x, Value y)
{
    switch (id) {
    case BuiltinId::IsGreater:
        return b.compare(Compare::Gt, x, y, false);
    case BuiltinId::IsGreaterEqual:
        return b.compare(Compare::Ge, x, y, false);
    case BuiltinId::IsLess:
        return b.compare(Compare::Lt, x, y, false);
    case BuiltinId::IsLessEqual:
        return b.compare(Compare::Le, x, y, false);
    case BuiltinId::IsLessGreater: {
        Value less = b.compare(Compare::Lt, x, y, false);
        return op(Binary::Or, less, b.compare(Compare::Gt, x, y, false));
    }
    default: {
        Value x_is_nan = b.compare(Compare::Ne, x, x, false);
        return op(Binary::Or, x_is_nan, b.compare(Compare::Ne, y, y, false));
    }
    }
}

Value BuiltinCode::alignment(BuiltinId id, BuiltinOperand of,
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
    if (id == BuiltinId::IsAligned)
        return b.compare(Compare::Eq, op(Binary::And, value, mask), word(0),
                         false);
    /* the distance to move: -value & mask up, -(value & mask) down */
    Value move;
    if (id == BuiltinId::AlignUp)
        move = op(Binary::And, op(Binary::Sub, word(0), value), mask);
    else
        move = op(Binary::Sub, word(0), op(Binary::And, value, mask));
    if (pointer)
        return b.offset(of.value, move);
    return b.convert(op(Binary::Add, value, move), Scalar::I64, of.scalar);
}

/* the bits of an object of `type` at byte `base` that no member or base
   class holds are left 0 in `bits`; false: a type whose bits the model does
   not tell */
static bool object_bits(const Context &context, Type type, uint64_t base,
                        OwnedArray<uint8_t> &bits)
{
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        if (!element || !array->has_bound())
            return false;
        for (uint64_t i = 0; i < array->bound(); i++)
            if (!object_bits(context, array->element(),
                             base + i * element->size, bits))
                return false;
        return true;
    }
    auto of = type.as_class();
    if (!of) {
        auto layout = context.layout(type);
        if (!layout)
            return false;
        uint64_t size = layout->size;
        /* (x87's: ten bytes of its sixteen) */
        if (type.is_floating_point() &&
            context.float_format(type.representation()) ==
                common::FloatFormat::X87Extended)
            size = 10;
        for (uint64_t i = 0; i < size; i++)
            bits[base + i] = 0xff;
        return true;
    }
    /* (a virtual base is placed by the complete object, which this does
       not ask) */
    if (of->has_virtual_bases())
        return false;
    if (of->is_polymorphic())
        for (uint64_t i = 0; i < 8; i++)
            bits[base + i] = 0xff;
    for (BaseClass direct : of->bases())
        if (!object_bits(context, Type::of_class(direct.base),
                         base + direct.offset, bits))
            return false;
    for (Declaration declared : of->members()) {
        auto member = declared.as_data_member();
        if (!member)
            continue;
        if (member->bit_width() == 0) {
            if (!object_bits(context, member->type(), base + member->offset(),
                             bits))
                return false;
            continue;
        }
        uint64_t first = (base + member->offset()) * 8 + member->bit_shift();
        for (uint64_t i = first; i < first + member->bit_width(); i++)
            bits[i / 8] = static_cast<uint8_t>(bits[i / 8] | 1U << (i % 8));
    }
    return true;
}

/* __builtin_clear_padding of the object of `type` at `at` */
bool Lowering::clear_padding(Type type, Value at, FunctionBuilder &b)
{
    OwnedArray<uint8_t> bits;
    bits.resize_zeroed(static_cast<size_t>(context.layout(type)->size));
    if (!object_bits(context, type, 0, bits))
        return false;
    int64_t offset = -1;
    for (uint8_t held : bits) {
        offset++;
        if (held == 0xff)
            continue;
        Place byte = {
            .address = b.offset(at, offset), .scalar = Scalar::U8, .align = 1};
        Value made = b.integer(vir::Type::I32, 0);
        if (held)
            made = b.binary(codegen::gen::Binary::And, b.load(byte),
                            b.integer(vir::Type::I32, held), false, false);
        b.store(byte, made);
    }
    return true;
}

/* a NaN of a string-literal's payload, quiet or not; another string is the
   C library's to read */
Value Lowering::nan(Expression e, Value text, FunctionBuilder &b)
{
    Scalar type = *scalar_of(e.type());
    bool signaling = e.called().builtin() == BuiltinId::SignalingNan;
    auto payload = context.nan_payload(*e.arguments().begin());
    FloatingFormat format = floating_format(type);
    if (payload && signaling) {
        /* (one of no payload would be an infinity: clang sets the next
           bit) */
        uint64_t fraction = *payload & (format.quiet - 1);
        if (fraction == 0)
            fraction = format.quiet >> 1;
        return b.bitcast(
            b.integer(format.type,
                      static_cast<int64_t>(format.infinity | fraction)),
            codegen::gen::scalar_type(type));
    }
    const char *name = "nan";
    if (signaling)
        name = "nans";
    if (type == Scalar::F32) {
        name = "nanf";
        if (signaling)
            name = "nansf";
    }
    codegen::gen::Signature signature;
    signature.result(type);
    signature.parameter(Scalar::Ptr);
    Symbol library = back_end.declared_function(name, strlen(name));
    return b.call(b.symbol_address(library.reference()), signature, &text, 1,
                  type, true);
}

/* [impl.clang]: __atomic_always_lock_free, __atomic_is_lock_free and
   __c11_atomic_is_lock_free: the value the evaluator has of them, else
   libatomic's */
Value Lowering::lock_free_query(Expression e, FunctionBuilder &b)
{
    if (auto known = constant(e))
        return b.integer(vir::Type::I32, *known);
    ScratchFrame<Value> given(context.scratch);
    for (Expression argument : e.arguments())
        given.append(expression(argument, b));
    if (e.called().builtin() == BuiltinId::AlwaysLockFree)
        return b.integer(vir::Type::I32, 0);
    /* (C11's is of the size alone: a typically aligned object) */
    Value object = b.integer(vir::Type::Ptr, 0);
    if (given.size() > 1)
        object = given[1];
    std::array passed = {b.to_piece(from_word(given[0], false, b), Scalar::I64),
                         object};
    return runtime_call("__atomic_is_lock_free", {passed.data(), passed.size()},
                        Scalar::Bool, false, b);
}

/* [ext:gnu_va_arg]: the next argument of the list, read (an object of
   class type copied to `into` or a temporary: its address) */
Value Lowering::variadic_argument(Expression e, FunctionBuilder &b,
                                  Optional<Value> into)
{
    using codegen::gen::Passing;
    Type type = e.type();
    Passed passed;
    Value none = b.integer(vir::Type::I32, 0);
    if (!passed_as(type, false, passed)) {
        refuse(e.where(), "abi:calls", "lowering a va_arg of this type");
        return none;
    }
    Passing how = codegen::gen::PassingRules::unnamed(passed.passing);
    if (passed.aggregate)
        how = passing_rules().variadic(how);
    if (!passed.aggregate) {
        uint32_t size = codegen::gen::scalar_size(passed.scalar);
        if (passed.scalar == Scalar::Ptr)
            size = word_bytes();
        uint8_t register_class = vir::VirClassInt;
        if (passed.scalar == Scalar::F32)
            register_class = vir::VirClassF32;
        else if (passed.scalar == Scalar::F64)
            register_class = vir::VirClassF64;
        how = {.kind = Passing::Kind::Registers,
               .pieces = 1,
               .classes = {register_class},
               .size = size,
               .align = size};
    }
    /* (a list of class type is given by reference) */
    Expression given = *e.arguments().begin();
    Value list;
    if (given.is_prvalue())
        list = expression(given, b);
    else
        list = address(given, b);
    Value at = b.next_argument(list, how);
    if (!at) {
        refuse(e.where(), "abi:calls", "lowering a va_arg on this target");
        return none;
    }
    /* (the lists hand out whole words) */
    uint32_t align = std::min(how.align, 8U);
    if (!passed.aggregate)
        return b.load({.address = at, .scalar = passed.scalar, .align = align});
    Value object = into.value_or(Value{});
    if (!into)
        object = temporary(type, b);
    auto layout = context.layout(type);
    b.copy(object, layout->alignment, at, align, layout->size);
    return object;
}

/* FLT_ROUNDS: arm64's FPCR.RMode plus one, mod 4; x86-64's x87 control
   word's RC (nearest, down, up, zero) as 1, 3, 2, 0, as clang reads it;
   WebAssembly has the first alone, as x86-64 without x87 */
Value Lowering::rounding_mode(FunctionBuilder &b)
{
    using codegen::gen::Binary;
    if (vir::target_is_wasm(back_end.target()))
        return b.integer(vir::Type::I32, 1);
    if (back_end.target() == vir::Target::X8664linux) {
        if (building && !back_end.has_x86_feature(*building, "x87"))
            return b.integer(vir::Type::I32, 1);
        Value held = b.slot(2, 2);
        OwnedArray<BackEnd::AssemblyOperand> operands;
        operands.append({.name = {}, .constraint = {"r", 1}});
        static constexpr std::string_view text = "fnstcw (%q0)";
        uint32_t statement =
            back_end.assembly({.text = {text.data(), text.size()},
                               .volatile_ = true,
                               .extended = true,
                               .outputs = 0},
                              operands, {}, {});
        const std::array<uint32_t, 6> words = {0, 1, 0, held.id, 0, 0};
        b.inline_assembly(statement, words.data(), words.size(),
                          vir::Type::Void);
        Value word =
            b.load({.address = held, .scalar = Scalar::U16, .align = 2});
        Value rc = b.binary(
            Binary::And,
            b.binary(Binary::Shr, b.convert(word, Scalar::U16, Scalar::I32),
                     b.integer(vir::Type::I32, 10), false, false),
            b.integer(vir::Type::I32, 3), false, false);
        Value shifted =
            b.binary(Binary::Shr, b.integer(vir::Type::I32, 0x2d),
                     b.binary(Binary::Shl, rc, b.integer(vir::Type::I32, 1),
                              false, false),
                     false, false);
        return b.binary(Binary::And, shifted, b.integer(vir::Type::I32, 3),
                        false, false);
    }
    Value x =
        b.binary(Binary::Add, b.fp_control(),
                 b.integer(vir::Type::I64, int64_t{1} << 22), false, false);
    x = b.binary(Binary::Shr, x, b.integer(vir::Type::I64, 22), false, false);
    return b.binary(Binary::And, b.convert(x, Scalar::I64, Scalar::I32),
                    b.integer(vir::Type::I32, 3), false, false);
}

/* the instruction TEXT, whose one operand is the general register it writes */
Value Lowering::register_read(const char *text, bool is_volatile,
                              vir::Type type, FunctionBuilder &b)
{
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append({.name = {}, .constraint = {"=r", 2}});
    uint32_t statement = back_end.assembly({.text = {text, strlen(text)},
                                            .volatile_ = is_volatile,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    /* one register output, x0 or rax, no inputs or clobbers */
    const std::array<uint32_t, 5> words = {1, 0, 0, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(), type);
}

/* [ext:clang_builtin_functions]: the thread pointer, TPIDR_EL0 or %fs:0 */
Value Lowering::thread_pointer(Expression e, FunctionBuilder &b)
{
    const char *text = "movq %%fs:0, %0";
    if (vir::target_is_wasm(back_end.target()))
        text = "global.get __tls_base\n\tlocal.set %0";
    else if (back_end.target() != vir::Target::X8664linux)
        text = "mrs %0, TPIDR_EL0";
    /* [impl.clang] "Target OS doesn't support __builtin_thread_pointer()":
       Windows' thread block is elsewhere */
    if (back_end.windows() && back_end.target() != vir::Target::A64Windows) {
        refuse(e.where(), "expr.call", "the thread pointer of this target");
        return b.integer(vir::Type::Ptr, 0);
    }
    return register_read(text, false, vir::Type::Ptr, b);
}

/* [ext:clang_builtin_functions]: arm64's virtual counter, as clang, and 0
   on WebAssembly; on x86-64 the rule has made it rdtsc */
Value Lowering::cycle_counter(FunctionBuilder &b)
{
    if (vir::target_is_wasm(back_end.target()))
        return b.integer(vir::Type::I64, 0);
    return register_read("mrs %0, CNTVCT_EL0", true, vir::Type::I64, b);
}

/* arm64's hints and barriers: the instruction's word, a barrier's CRm (its
   constant operand) in bits 8-11, as the C walker does */
struct ArmHint {
    std::string_view name;
    uint32_t word;
};
static constexpr std::array<ArmHint, 10> arm_hints = {
    {{.name = "__builtin_arm_nop", .word = 0xd503201f},
     {.name = "__builtin_arm_yield", .word = 0xd503203f},
     {.name = "__builtin_arm_wfe", .word = 0xd503205f},
     {.name = "__builtin_arm_wfi", .word = 0xd503207f},
     {.name = "__builtin_arm_sev", .word = 0xd503209f},
     {.name = "__builtin_arm_sevl", .word = 0xd50320bf},
     {.name = "__builtin_arm_clrex", .word = 0xd5033f5f},
     {.name = "__builtin_arm_isb", .word = 0xd50330df},
     {.name = "__builtin_arm_dmb", .word = 0xd50330bf},
     {.name = "__builtin_arm_dsb", .word = 0xd503309f}}};

/* arm64's CRC32 instructions, by the builtin's name */
struct ArmCrc32 {
    std::string_view name;
    std::string_view text;
};
static constexpr auto arm_crc32_instructions = std::to_array<ArmCrc32>({
    {.name = "__builtin_arm_crc32b", .text = "crc32b %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32h", .text = "crc32h %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32w", .text = "crc32w %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32d", .text = "crc32x %w0, %w1, %x2"},
    {.name = "__builtin_arm_crc32cb", .text = "crc32cb %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32ch", .text = "crc32ch %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32cw", .text = "crc32cw %w0, %w1, %w2"},
    {.name = "__builtin_arm_crc32cd", .text = "crc32cx %w0, %w1, %x2"},
});

Value Lowering::arm_crc32(Expression e, FunctionBuilder &b)
{
    std::array<Value, 2> given;
    uint32_t count = 0;
    for (Expression argument : e.arguments())
        given[count++] = expression(argument, b);
    std::string_view name = e.called().builtin_descriptor()->spelling;
    std::string_view text;
    for (const ArmCrc32 &one : arm_crc32_instructions)
        if (one.name == name)
            text = one.text;
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append(
        {.name = {}, .constraint = {"=r", 2}, .scalar = Scalar::U32});
    operands.append({.name = {}, .constraint = {"r", 1}});
    operands.append({.name = {}, .constraint = {"r", 1}});
    uint32_t statement = back_end.assembly({.text = {text.data(), text.size()},
                                            .volatile_ = false,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    /* SPEC-vir.md 8.6: operand 0 in w0, 1 in w0 and 2 in register 1, which
       is not clobbered */
    const std::array<uint32_t, 9> words = {
        1, 2, 0, 1, given[0].id, 2 | 1 << 8, given[1].id, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(),
                             vir::Type::I32);
}

/* the register `units` names, appended to `written` at `size`; o0:op1:CRn:
   CRm:op2, which the rule has checked, is s<o0>_<op1>_c<CRn>_c<CRm>_<op2>;
   false: no name the assembler takes */
bool Lowering::register_name(StringUnits units, std::array<char, 80> &written,
                             size_t &size) const
{
    constexpr std::array<std::string_view, 5> before = {"s", "_", "_c", "_c",
                                                        "_"};
    bool fields = false;
    for (uint32_t i = 0; i < units.count; i++)
        fields = fields || context.code_unit(units, i) == ':';
    uint32_t field = 0;
    for (uint32_t i = 0; i < units.count; i++) {
        auto c = static_cast<char>(context.code_unit(units, i));
        if (!c)
            break;
        std::string_view prefix;
        if (fields && (i == 0 || c == ':'))
            prefix = before[field++];
        for (char p : prefix) {
            if (size + 1 >= written.size())
                return false;
            written[size++] = p;
        }
        if (c == ':')
            continue;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_') ||
            size + 1 >= written.size())
            return false;
        written[size++] = c;
    }
    return true;
}

/* [ext:clang_builtin_functions] <arm_acle.h>'s hints, barriers, trap and
   system register read */
Value Lowering::arm_builtin(Expression e, FunctionBuilder &b)
{
    Value none = b.integer(vir::Type::I32, 0);
    BuiltinId id = e.called().builtin();
    Optional<Expression> argument;
    for (Expression given : e.arguments())
        argument = given;
    if (id == BuiltinId::ArmTrap) {
        if (auto number = constant(*argument))
            b.debugtrap(static_cast<uint32_t>(*number));
        return none;
    }
    if (id == BuiltinId::ArmHint) {
        std::string_view name = e.called().builtin_descriptor()->spelling;
        for (const ArmHint &hint : arm_hints) {
            if (hint.name != name)
                continue;
            uint32_t word = hint.word;
            if (argument)
                if (auto option = constant(*argument))
                    word |= static_cast<uint32_t>(*option) << 8;
            b.hint(word);
        }
        return none;
    }
    /* (the register a string literal names, as clang's llvm.read_register) */
    Expression text = argument->without_conversions();
    std::array<char, 80> written = {"mrs %0, "};
    size_t size = strlen(written.data());
    bool named = text.kind() == ExpressionKind::StringLiteral;
    if (named)
        named = register_name(text.string_units(), written, size);
    if (!named) {
        refuse(e.where(), "expr.call", "a system register that is not a name");
        return b.integer(vir::Type::I64, 0);
    }
    OwnedArray<BackEnd::AssemblyOperand> operands;
    operands.append(
        {.name = {}, .constraint = {"=r", 2}, .scalar = Scalar::U64});
    uint32_t statement = back_end.assembly({.text = {written.data(), size},
                                            .volatile_ = true,
                                            .extended = true,
                                            .outputs = 1},
                                           operands, {}, {});
    const std::array<uint32_t, 5> words = {1, 0, 0, 1, 0};
    return b.inline_assembly(statement, words.data(), words.size(),
                             vir::Type::I64);
}

/* [ext:clang_builtin_functions] __builtin_cpu_init, _supports and _is: as
   clang, reads of the tables libgcc or compiler-rt fills */
Value Lowering::cpu_builtin(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    Value none = b.integer(vir::Type::I32, 0);
    BuiltinId id = e.called().builtin();
    if (back_end.target() != vir::Target::X8664linux) {
        refuse(e.where(), "expr.call", "a CPU builtin of this target");
        return none;
    }
    if (id == BuiltinId::CpuInit) {
        codegen::gen::Signature signature;
        Symbol fill = back_end.declared_function("__cpu_indicator_init", 20);
        b.call(b.symbol_address(fill.reference()), signature, {}, 0,
               Scalar::Ptr, false);
        return none;
    }
    bool is = id == BuiltinId::CpuIs;
    Expression text = (*e.arguments().begin()).without_conversions();
    if (text.kind() != ExpressionKind::StringLiteral) {
        refuse(e.where(), "expr.call", "a CPU builtin's name");
        return none;
    }
    StringUnits units = text.string_units();
    /* (one with a null character in it names none) */
    std::array<char, 64> name{};
    bool fits = units.count < name.size();
    for (uint32_t i = 0; fits && i < units.count; i++) {
        name[i] = static_cast<char>(context.code_unit(units, i));
        fits = name[i] != '\0';
    }
    Optional<BackEnd::CpuQuery> query;
    if (fits)
        query = back_end.x86_cpu_query(name.data(), is);
    /* (the rule has warned of an unknown feature, which none has, and
       rejected an unknown CPU) */
    if (!query)
        return none;
    if (!query->table[0])
        return none;
    uint32_t words = 3;
    if (!strcmp(query->table, "__cpu_model"))
        words = 4;
    Symbol table = back_end.declared_bytes(query->table, strlen(query->table),
                                           uint64_t{4} * words, 4);
    Value at =
        b.offset(b.symbol_address(table.reference()), int64_t{4} * query->word);
    Value word = b.load({.address = at, .scalar = Scalar::U32, .align = 4});
    if (is)
        return b.compare(codegen::gen::Compare::Eq, word,
                         b.integer(vir::Type::I32, query->value), false);
    word = b.binary(Binary::Shr, word, b.integer(vir::Type::I32, query->value),
                    false, false);
    return b.binary(Binary::And, word, b.integer(vir::Type::I32, 1), false,
                    false);
}

/* a function <immintrin.h> declares and defines nowhere, an instruction;
   none: `e` calls no such function */
Optional<Value> Lowering::header_instruction(Expression e, FunctionBuilder &b)
{
    X86Operation operation = e.called().header_instruction();
    if (back_end.target() != vir::Target::X8664linux ||
        operation == X86Operation::None)
        return none_value;
    if (auto made = X86Builtins(*this, b).instruction(operation, e))
        return made;
    refuse(e.where(), "expr.call",
           "a function of the x86 headers that is an instruction");
    return b.integer(vir::Type::I32, 0);
}

/* [ext:clang_bit_int]: a builtin function of a _BitInt's own width: the
   generic bit functions, rotations and alignments */
static bool takes_bit_precise(BuiltinId id)
{
    switch (id) {
    case BuiltinId::Popcountg:
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight:
    case BuiltinId::StdcLeadingZeros:
    case BuiltinId::StdcLeadingOnes:
    case BuiltinId::StdcTrailingZeros:
    case BuiltinId::StdcTrailingOnes:
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcFirstTrailingOne:
    case BuiltinId::StdcCountZeros:
    case BuiltinId::StdcCountOnes:
    case BuiltinId::StdcHasSingleBit:
    case BuiltinId::StdcBitWidth:
    case BuiltinId::StdcBitFloor:
    case BuiltinId::StdcBitCeil:
        return true;
    default:
        return false;
    }
}

/* [ext:clang_builtin_functions]: the items of an os_log() format written
   into the buffer, at any alignment; an argument in none is not evaluated */
Value Lowering::os_log(Expression e, FunctionBuilder &b)
{
    ScratchFrame<Expression> arguments(context.scratch);
    for (Expression argument : e.arguments())
        arguments.append(argument);
    auto read = context.os_log_layout(arguments[1], arguments.size() - 2);
    VCHECK(read && !read->error);
    cc::OsLogLayout layout = *read;
    Value buffer = expression(arguments[0], b);
    ScratchFrame<Value> values(context.scratch);
    for (uint32_t i = 0; i < layout.count; i++) {
        cc::OsLogItem &item = layout.items[i];
        Value value;
        if (item.argument < 0) {
            vir::Type of = vir::Type::I32;
            if (item.size == 8)
                of = vir::Type::I64;
            value = b.integer(of, static_cast<int64_t>(item.value));
        } else {
            Expression argument =
                arguments[2 + static_cast<uint32_t>(item.argument)];
            auto scalar = scalar_of(argument.type());
            if (!scalar) {
                refuse(e.where(), "ext:builtins",
                       "lowering an os_log() argument of this type");
                return buffer;
            }
            value = expression(argument, b);
            item.size =
                static_cast<uint8_t>(codegen::gen::scalar_size(*scalar));
        }
        values.append(value);
    }
    int64_t at = 0;
    auto put = [&](Value value, Scalar scalar) {
        b.store({.address = b.offset(buffer, at), .scalar = scalar, .align = 1},
                value);
        at += codegen::gen::scalar_size(scalar);
    };
    auto byte = [&](uint32_t value) {
        put(b.integer(vir::Type::I32, value), Scalar::U8);
    };
    byte(layout.summary());
    byte(layout.count);
    for (uint32_t i = 0; i < layout.count; i++) {
        const cc::OsLogItem &item = layout.items[i];
        byte(item.descriptor);
        byte(item.size);
        if (item.argument >= 0) {
            Expression argument =
                arguments[2 + static_cast<uint32_t>(item.argument)];
            put(values[i], *scalar_of(argument.type()));
        } else if (item.size == 8) {
            put(values[i], Scalar::U64);
        } else if (item.size) {
            put(values[i], Scalar::U32);
        }
    }
    return buffer;
}

/* __builtin_alloca: `size` bytes that the function's end gives back */
Value Lowering::stack_space(Expression e, Value size, FunctionBuilder &b,
                            bool zeroed)
{
    /* [ext:clang_vla]: a variable length array's end gives the stack
       back, a later alloca's block with it */
    for (const LiveObject &object : live)
        if (object.kind == LiveObject::Kind::Object && !object.of)
            refuse(e.where(), "expr",
                   "lowering __builtin_alloca where a variable length "
                   "array is in scope");
    /* (the handler's end gives the stack back; cl refuses it too) */
    for (const LiveObject &object : live)
        if (object.kind == LiveObject::Kind::Handled &&
            context.microsoft_layout()) {
            refuse(e.where(), "except.handle",
                   "__builtin_alloca in a handler, by Microsoft's ABI");
            break;
        }
    Value space = zeroed ? zeroed_allocation(size, b) : b.stack_allocate(size);
    keep_stack(b);
    return space;
}

/* [impl.clang]: the operation of a builtin function's call */
Value Lowering::builtin_call(Expression e, FunctionBuilder &b,
                             Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    if (id == BuiltinId::VaArg)
        return variadic_argument(e, b, into);
    if (id == BuiltinId::X86 && vir::target_is_wasm(back_end.target()))
        return WasmBuiltins(*this, b).call(e, into);
    if (id == BuiltinId::X86)
        return X86Builtins(*this, b).call(e, into);
    if (e.called().builtin_descriptor()->atomic && id != BuiltinId::ThreadFence)
        return atomic_call(e, b, into);
    Value none = b.integer(vir::Type::I32, 0);
    if (id == BuiltinId::Assume) {
        assume(e.argument(0), b);
        return none;
    }
    switch (id) {
    case BuiltinId::FltRounds:
        return rounding_mode(b);
    case BuiltinId::ThreadPointer:
        return thread_pointer(e, b);
    case BuiltinId::CycleCounter:
        return cycle_counter(b);
    /* the stack pointer, after the prologue (as clang) */
    case BuiltinId::StackAddress:
        return b.stack_save();
    case BuiltinId::ResultAddress:
        if (result_in_memory)
            return *result_object;
        return b.integer(vir::Type::Ptr, 0);
    case BuiltinId::ArmSve:
        return sve_builtin(e, b, into);
    case BuiltinId::ArmCrc32:
        return arm_crc32(e, b);
    case BuiltinId::ArmHint:
    case BuiltinId::ArmTrap:
    case BuiltinId::ArmRsr64:
        return arm_builtin(e, b);
    case BuiltinId::OsLogFormat:
        return os_log(e, b);
    case BuiltinId::CpuInit:
    case BuiltinId::CpuIs:
    case BuiltinId::CpuSupports:
        return cpu_builtin(e, b);
    default:
        break;
    }
    if (id == BuiltinId::ObjectSize) {
        /* [ext:gnu_attributes]: the size the caller passed */
        auto asked = constant(*std::next(e.arguments().begin()));
        if (asked)
            if (auto passed = passed_size(*e.arguments().begin(),
                                          static_cast<uint64_t>(*asked), b))
                return to_word(*passed, b);
        if (auto known = constant(e))
            return to_word(b.integer(vir::Type::I64, *known), b);
        /* (an object the analysis did not find: the largest size, or the
           least of the kinds that ask for a minimum) */
        auto kind = constant(*std::next(e.arguments().begin()));
        if (!kind) {
            refuse(e.where(), "expr.call", "an object size of this kind");
            return none;
        }
        int64_t size = -1;
        if (*kind & 2)
            size = 0;
        return to_word(b.integer(vir::Type::I64, size), b);
    }
    /* (what is not known to be lock-free libatomic says) */
    if (id == BuiltinId::AlwaysLockFree || id == BuiltinId::IsLockFree)
        return lock_free_query(e, b);
    if (BigIntegerLowering::is_builtin(*this, e))
        return BigIntegerLowering(*this, b).builtin(e, into);
    if (computes_in_two_words(e))
        return two_word_builtin(e, b, into);
    if (id == BuiltinId::Powi)
        return power_of_integer(e, b, into);
    if (auto made = float_builtin(e, b, into))
        return *made;
    if ((id == BuiltinId::QuietNan || id == BuiltinId::SignalingNan) &&
        is_extended(wide_kind(e.type())))
        return wide_nan(e, expression(*e.arguments().begin(), b), b, into);
    Scalar to = Scalar::I32;
    ScratchFrame<Value> values(context.scratch);
    std::array<BuiltinOperand, 8> operands;
    uint32_t count = 0;
    bool held = true;
    if (!e.type().is_void()) {
        held = static_cast<bool>(scalar_of(e.type()));
        to = scalar_of(e.type()).value_or(to);
    }
    for (Expression argument : e.arguments()) {
        auto scalar = scalar_of(argument.type());
        /* (a va_list of class type is passed by reference) */
        if (argument.is_prvalue())
            held = held && scalar;
        if (!held) {
            refuse(e.where(), "basic.fundamental",
                   "lowering a builtin of this type");
            return none;
        }
        Value value;
        if (argument.is_prvalue())
            value = expression(argument, b);
        else
            value = address(argument, b);
        /* [ext:clang_bit_int]: of a _BitInt narrower than its holder, the
           builtins that take its own width, and the alignments */
        uint32_t width = 0;
        if (auto narrower = padded_width(argument.type().loaded_type());
            narrower && !e.called().builtin_descriptor()->atomic) {
            if (!takes_bit_precise(id)) {
                refuse(e.where(), "ext:clang_bit_int",
                       "lowering this builtin of a _BitInt");
                return none;
            }
            width = *narrower;
        }
        values.append(value);
        if (count < operands.size())
            operands[count++] = {.value = value,
                                 .scalar = scalar.value_or(Scalar::Ptr),
                                 .width = width};
    }
    if (!held) {
        refuse(e.where(), "basic.fundamental",
               "lowering a builtin of this type");
        return none;
    }
    BuiltinCode code(b, back_end.target());
    auto pointee = [&](uint32_t i) {
        for (Expression argument : e.arguments())
            if (i-- == 0)
                return argument.type().as_pointer()->pointee();
        VBUG("a builtin without its operand");
    };
    switch (id) {
    case BuiltinId::Expect:
    case BuiltinId::Launder:
    case BuiltinId::AssumeAligned:
        return values[0];
    case BuiltinId::Discard:
        return none;
    case BuiltinId::Trap:
        b.trap();
        return none;
    case BuiltinId::Unreachable:
        b.unreachable();
        return none;
    /* [impl.clang]: libgcc's function, and nothing on x86-64, whose
       instruction cache follows what is written */
    case BuiltinId::ClearCache:
        if (back_end.target() != vir::Target::X8664linux) {
            std::array<Value, 2> range = {values[0], values[1]};
            (void)runtime_call("__clear_cache", {range.data(), range.size()},
                               none_value, false, b);
        }
        return none;
    case BuiltinId::Debugtrap:
        b.debugtrap(0xf000);
        return none;
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
        /* (of one bit, itself) */
        if (operands[0].scalar == Scalar::Bool)
            return values[0];
        return code.bits(id, operands[0], to);
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
        if (count == 2)
            return code.bits_or(id, operands[0], values[1], to);
        return code.bits(id, operands[0], to);
    case BuiltinId::Clz:
    case BuiltinId::Ctz:
    case BuiltinId::Popcount:
    case BuiltinId::Popcountg:
    case BuiltinId::Parity:
    case BuiltinId::Ffs:
    case BuiltinId::Clrsb:
    case BuiltinId::Bswap:
    case BuiltinId::Bitreverse:
    case BuiltinId::StdcBitCeil:
    case BuiltinId::StdcBitFloor:
    case BuiltinId::StdcBitWidth:
    case BuiltinId::StdcCountOnes:
    case BuiltinId::StdcCountZeros:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstTrailingOne:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcHasSingleBit:
    case BuiltinId::StdcLeadingOnes:
    case BuiltinId::StdcLeadingZeros:
    case BuiltinId::StdcTrailingOnes:
    case BuiltinId::StdcTrailingZeros:
        return code.bits(id, operands[0], to);
    case BuiltinId::RotateLeft:
    case BuiltinId::StdcRotateLeft:
        return code.rotate(operands[0], operands[1], false);
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateRight:
        return code.rotate(operands[0], operands[1], true);
    case BuiltinId::AddCarry:
    case BuiltinId::SubCarry:
        return code.carry(id == BuiltinId::SubCarry, operands[0], values[1],
                          values[2], values[3]);
    case BuiltinId::AddOverflow:
        return code.overflow(codegen::gen::Binary::Add, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::SubOverflow:
        return code.overflow(codegen::gen::Binary::Sub, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::MulOverflow:
        return code.overflow(codegen::gen::Binary::Mul, operands[0],
                             operands[1], values[2], *scalar_of(pointee(2)));
    case BuiltinId::IsNan:
    case BuiltinId::IsInf:
    case BuiltinId::IsFinite:
    case BuiltinId::IsNormal:
    case BuiltinId::IsSubnormal:
    case BuiltinId::IsZero:
    case BuiltinId::IsSignaling:
    case BuiltinId::IsInfSign:
    case BuiltinId::Signbit:
        return code.classification(id, operands[0], 0);
    case BuiltinId::IsFpClass: {
        auto classes = constant(*std::next(e.arguments().begin()));
        if (!classes)
            break;
        return code.classification(id, operands[0],
                                   static_cast<uint64_t>(*classes));
    }
    case BuiltinId::FpClassify:
        return code.classify(values, operands[5]);
    case BuiltinId::IsGreater:
    case BuiltinId::IsGreaterEqual:
    case BuiltinId::IsLess:
    case BuiltinId::IsLessEqual:
    case BuiltinId::IsLessGreater:
    case BuiltinId::IsUnordered:
        return code.comparison(id, values[0], values[1]);
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
        return code.alignment(id, operands[0], operands[1]);
    case BuiltinId::QuietNan:
    case BuiltinId::SignalingNan:
        return nan(e, values[0], b);
    case BuiltinId::Fabs:
    case BuiltinId::Fabsf:
    /* (a long double that is a double) */
    case BuiltinId::Fabsl:
        return b.absolute(values[0]);
    case BuiltinId::CopySign:
        return code.copy_sign(operands[0], operands[1]);
    case BuiltinId::ReturnAddress:
    case BuiltinId::FrameAddress: {
        auto level = constant(*e.arguments().begin());
        if (!level)
            break;
        if (id == BuiltinId::ReturnAddress)
            return b.return_address(static_cast<uint32_t>(*level));
        return b.frame_address(static_cast<uint32_t>(*level));
    }
    case BuiltinId::Setjmp:
        return b.set_jump(values[0]);
    case BuiltinId::Longjmp:
        b.long_jump(values[0]);
        return none;
    case BuiltinId::ClearPadding:
        if (!clear_padding(pointee(0), values[0], b))
            break;
        return none;
    /* [abi:class-types]: the virtual table pointer is at the object's
       start */
    case BuiltinId::GetVtablePointer:
        return b.load(pointer_place(values[0]));
    case BuiltinId::TriviallyRelocate: {
        auto layout = context.layout(pointee(0));
        Value size = b.binary(
            codegen::gen::Binary::Mul, from_word(values[2], false, b),
            b.integer(vir::Type::I64, static_cast<int64_t>(layout->size)),
            false, false);
        codegen::gen::Signature signature;
        signature.result(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(Scalar::Ptr);
        signature.parameter(word_scalar());
        Symbol move = back_end.declared_function("memmove", 7);
        const std::array<Value, 3> passed = {values[0], values[1],
                                             to_word(size, b)};
        return b.call(b.symbol_address(move.reference()), signature,
                      passed.data(), 3, Scalar::Ptr, true);
    }
    case BuiltinId::VaStart:
        b.start_list(values[0]);
        return none;
    case BuiltinId::VaEnd:
        return none;
    case BuiltinId::VaCopy: {
        Type list = context.builtin_va_list(e.where());
        auto layout = context.layout(list);
        b.copy(values[0], layout->alignment, values[1], layout->alignment,
               layout->size);
        return none;
    }
    case BuiltinId::Alloca:
    case BuiltinId::AllocaUninitialized:
        return stack_space(e, from_word(values[0], false, b), b,
                           id == BuiltinId::Alloca);
    /* the stack pointer is a multiple of 16 bytes: more (the alignment is
       in bits) is rounded up in a block that much larger */
    case BuiltinId::AllocaWithAlign:
    case BuiltinId::AllocaWithAlignUninitialized: {
        auto asked = constant(e.argument(1));
        if (!asked)
            break;
        int64_t align = *asked / 8;
        Value size = from_word(values[0], false, b);
        bool zeroed = id == BuiltinId::AllocaWithAlign;
        if (align <= 16)
            return stack_space(e, size, b, zeroed);
        size = b.binary(codegen::gen::Binary::Add, size,
                        b.integer(vir::Type::I64, align - 16), false, false);
        return code.alignment(
            BuiltinId::AlignUp,
            {.value = stack_space(e, size, b, zeroed), .scalar = Scalar::Ptr},
            {.value = b.integer(vir::Type::I64, align), .scalar = Scalar::I64});
    }
    case BuiltinId::CoroutineResume:
    case BuiltinId::CoroutineDestroy:
    case BuiltinId::CoroutineDone:
    case BuiltinId::CoroutinePromise:
    case BuiltinId::CoroutineNoop:
        return coroutine_builtin(e, id, values, b);
    case BuiltinId::ThreadFence:
        b.fence();
        return none;
    default:
        break;
    }
    refuse(e.where(), "expr.call", "lowering this builtin");
    return none;
}

} // namespace cplusplus::sema

} // extern "C++"
