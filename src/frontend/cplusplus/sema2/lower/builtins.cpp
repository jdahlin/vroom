/*
 * builtins.cpp: [impl.clang] the calls of the builtins that are operations
 * of their own, not of the C library's functions: their code
 * (builtin-code.h) and what of the function each needs.
 */
#include <array>
#include <bit>
#include <limits>
#include "builtin-code.h"
#include "lowering.h"

namespace cplusplus::sema2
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
    if (scalar_bits(of.scalar) >= 32) {
        Optional<vir::Op> direct;
        if (id == BuiltinId::Clz)
            direct = vir::Op::Clz;
        else if (id == BuiltinId::Ctz)
            direct = vir::Op::Ctz;
        if (direct)
            return b.convert(b.bits(*direct, of.value, vir::VirInsnFlagNz),
                             of.scalar, to);
        if (id == BuiltinId::Bswap || id == BuiltinId::Bswapg)
            return b.bits(vir::Op::Bswap, of.value);
        if (id == BuiltinId::Popcount || id == BuiltinId::Popcountg ||
            id == BuiltinId::StdcCountOnes)
            return b.convert(b.population(of.value, popcount), of.scalar, to);
    }
    uint32_t width = scalar_bits(of.scalar);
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
        made = b.population(inverted, popcount);
        break;
    case BuiltinId::Parity:
        made = op(Binary::And, b.population(x, popcount), word(1));
        break;
    case BuiltinId::StdcHasSingleBit:
        made = test(Compare::Eq, b.population(x, popcount), word(1));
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
        Value value = b.convert(of.value, of.scalar, Scalar::I64);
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
            type.fundamental_type() == FundamentalType::LongDouble)
            return false;
        for (uint64_t i = 0; i < size; i++)
            bits[base + i] = 0xff;
        return true;
    }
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
    Expression written = *e.arguments().begin();
    while (written.kind() == ExpressionKind::Conversion)
        written = written.operand();
    Optional<uint64_t> payload;
    if (written.kind() == ExpressionKind::StringLiteral)
        payload = context.nan_payload(written.string_units());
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

/* [impl.clang]: a call of an atomic builtin whose operands are evaluated */
Value Lowering::atomic_call(Expression e, const ScratchFrame<Value> &arguments,
                            BuiltinCode &code, FunctionBuilder &b)
{
    BuiltinId id = e.called().builtin();
    Value none = b.integer(vir::Type::I32, 0);
    BuiltinCode::Atomic object = {.at = arguments[0]};
    if (id == BuiltinId::AtomicTestAndSet || id == BuiltinId::AtomicClear) {
        object.size = 1;
        object.held = Scalar::U8;
        if (id == BuiltinId::AtomicClear) {
            code.atomic_store(object, none);
            return none;
        }
        Value old = code.atomic_exchange(object, b.integer(vir::Type::I32, 1));
        return b.compare(codegen::gen::Compare::Ne, old, none, false);
    }
    Type held = (*e.arguments().begin()).type().as_pointer()->pointee();
    auto layout = context.layout(held);
    auto scalar = scalar_of(held);
    /* (clang calls libatomic for another size and for an object less aligned
       than its size) */
    if (!layout || !std::has_single_bit(layout->size) || layout->size > 8 ||
        layout->alignment < layout->size) {
        refuse(e.where(), "expr.call",
               "an atomic builtin of an object libatomic operates on");
        return none;
    }
    object.size = static_cast<uint32_t>(layout->size);
    object.held = scalar.value_or(Scalar::U64);
    if (object.held == Scalar::F32 || object.held == Scalar::F64)
        object.held = Scalar::U64;
    switch (id) {
    case BuiltinId::AtomicLoad:
    case BuiltinId::AtomicStore:
        code.atomic_move(id, object, arguments[1], none);
        return none;
    case BuiltinId::AtomicExchange:
        code.atomic_move(id, object, arguments[1], arguments[2]);
        return none;
    case BuiltinId::AtomicLoadN:
        return code.atomic_load(object);
    case BuiltinId::AtomicStoreN:
        code.atomic_store(object, arguments[1]);
        return none;
    case BuiltinId::AtomicExchangeN:
    case BuiltinId::SyncSwap:
    case BuiltinId::SyncLockTestAndSet:
        return code.atomic_exchange(object, arguments[1]);
    case BuiltinId::AtomicCompareExchange:
        return code.atomic_compare_exchange_at(
            object, arguments[1], code.loaded_bits(object, arguments[2]));
    case BuiltinId::AtomicCompareExchangeN:
        return code.atomic_compare_exchange_at(
            object, arguments[1], code.atomic_bits(object, arguments[2]));
    case BuiltinId::SyncValCompareAndSwap:
    case BuiltinId::SyncBoolCompareAndSwap: {
        Value same;
        Value old = code.atomic_compare_exchange(object, arguments[1],
                                                 arguments[2], same);
        if (id == BuiltinId::SyncBoolCompareAndSwap)
            return same;
        return old;
    }
    case BuiltinId::SyncLockRelease: {
        BuiltinCode::Atomic bits = object;
        bits.held = Scalar::U64;
        code.atomic_store(bits, b.integer(vir::Type::I64, 0));
        return none;
    }
    default:
        return code.atomic_operation(id, object, arguments[1]);
    }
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
    Passing how = passed.passing;
    if (!passed.aggregate) {
        uint32_t size = codegen::gen::scalar_size(passed.scalar);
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

/* the functions <immintrin.h> declares and defines nowhere: clang's
   builtins of the header's names */
struct HeaderInstruction {
    const char *name = "";
    /* the instruction ("": one with operands, not lowered yet) */
    const char *text = "";
};
static constexpr std::array<HeaderInstruction, 13> header_instructions = {{
    {.name = "_mm_pause", .text = "pause"},
    {.name = "_mm_lfence", .text = "lfence"},
    {.name = "_mm_mfence", .text = "mfence"},
    {.name = "_mm_sfence", .text = "sfence"},
    {.name = "_mm_clflush"},
    {.name = "_m_prefetch"},
    {.name = "_m_prefetchw"},
    {.name = "_mm_setcsr"},
    {.name = "_mm_getcsr"},
    {.name = "__rdtsc"},
    {.name = "__cpuid"},
    {.name = "__cpuidex"},
    {.name = "_xgetbv"},
}};

bool Lowering::header_instruction(Expression e, FunctionBuilder &b)
{
    Function f = e.called();
    if (back_end.target() != vir::Target::X8664linux || f.body() ||
        !Declaration(f).has_c_language_linkage())
        return false;
    size_t length = 0;
    const char *name = context.spelling(f.name(), &length);
    Optional<HeaderInstruction> found;
    for (HeaderInstruction known : header_instructions)
        if (strlen(known.name) == length && !memcmp(known.name, name, length))
            found = known;
    if (!found)
        return false;
    if (!*found->text) {
        refuse(e.where(), "expr.call",
               "a function of the x86 headers that is an instruction");
        return true;
    }
    OwnedArray<BackEnd::AssemblyOperand> operands;
    OwnedArray<CheckedSpan<const char>> clobbers;
    OwnedArray<uint32_t> targets;
    BackEnd::AssemblyText text{.text = {found->text, strlen(found->text)},
                               .volatile_ = true,
                               .extended = true};
    uint32_t statement = back_end.assembly(text, operands, clobbers, targets);
    /* (no result, no input, nothing clobbered) */
    std::array<uint32_t, 4> words{};
    b.inline_assembly(statement, words.data(), words.size(), vir::Type::Void);
    return true;
}

/* [impl.clang]: the operation of a builtin function's call */
Value Lowering::builtin_call(Expression e, FunctionBuilder &b,
                             Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    if (id == BuiltinId::VaArg)
        return variadic_argument(e, b, into);
    Value none = b.integer(vir::Type::I32, 0);
    /* (no operand of these is evaluated) */
    if (id == BuiltinId::Assume)
        return none;
    if (id == BuiltinId::ObjectSize) {
        if (auto known = constant(e))
            return b.integer(vir::Type::I64, *known);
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
        return b.integer(vir::Type::I64, size);
    }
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
        values.append(value);
        if (count < operands.size())
            operands[count++] = {.value = value,
                                 .scalar = scalar.value_or(Scalar::Ptr)};
    }
    if (!held) {
        refuse(e.where(), "basic.fundamental",
               "lowering a builtin of this type");
        return none;
    }
    BuiltinCode code(b, back_end.target(), popcount_instruction);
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
    case BuiltinId::Debugtrap:
        b.debugtrap(0xf000);
        return none;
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
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverse:
    case BuiltinId::Bitreverseg:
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
        return b.absolute(values[0]);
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
        return b.load(
            {.address = values[0], .scalar = Scalar::Ptr, .align = 8});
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
        /* [ext:clang_vla]: a variable length array's end gives the stack
           back, a later alloca's block with it */
        for (const LiveObject &object : live)
            if (!object.of)
                refuse(e.where(), "expr",
                       "lowering __builtin_alloca where a variable length "
                       "array is in scope");
        return b.stack_allocate(values[0]);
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
        if (strncmp(e.called().builtin_descriptor()->spelling, "__atomic_",
                    9) == 0 ||
            strncmp(e.called().builtin_descriptor()->spelling, "__sync_", 7) ==
                0) {
            if (id != BuiltinId::IsLockFree && id != BuiltinId::AlwaysLockFree)
                return atomic_call(e, values, code, b);
        }
        break;
    }
    refuse(e.where(), "expr.call", "lowering this builtin");
    return none;
}

} // namespace cplusplus::sema2
