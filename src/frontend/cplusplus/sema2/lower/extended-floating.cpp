/*
 * extended-floating.cpp: [basic.fundamental]/12 lowering of the
 * floating-point types VIR has no scalar of: long double where it is x87's
 * 80 bits (x86-64 Linux) or binary128 (arm64 Linux), and __float128
 * ([ext:gnu_float128]).  As of an __int128 (wide.cpp) a value is a 16-byte
 * object and an expression's value its address.  x87's operations are
 * VIR's x87 instructions on such objects; binary128's are compiler-rt's
 * (libgcc's) functions.  Where long double is double it is a scalar like
 * any other.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Runtime;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* none: a type a scalar holds, or one not lowered */
WideKind Lowering::wide_kind(Type type) const
{
    FundamentalType which = type.atomic_value().representation();
    if (which == FundamentalType::Int128)
        return WideKind::Signed128;
    if (which == FundamentalType::UnsignedInt128)
        return WideKind::Unsigned128;
    if (is_big_integer(which))
        return WideKind::Big;
    if (is_bit_int(which) && bit_int_width(which) > 64) {
        if (context.is_signed(which))
            return WideKind::SignedBits;
        return WideKind::UnsignedBits;
    }
    if (which == FundamentalType::Float16 || which == FundamentalType::Fp16)
        return WideKind::Half;
    if (which == FundamentalType::Bfloat16)
        return WideKind::Bfloat;
    if (which != FundamentalType::LongDouble &&
        which != FundamentalType::Float128)
        return WideKind::None;
    /* (Windows' x87 long double of MinGW is not built) */
    if (back_end.windows())
        return WideKind::None;
    switch (context.float_format(which)) {
    case common::FloatFormat::X87Extended:
        return WideKind::X87;
    case common::FloatFormat::Binary128:
        return WideKind::Binary128;
    default:
        return WideKind::None;
    }
}

/* the value's bytes as an object of the target's format holds them, as two
   words */
void Lowering::store_wide_constant(Value at, ConstantValue value, Type type,
                                   FunctionBuilder &b)
{
    if (is_big(wide_kind(type))) {
        BigIntegerLowering(*this, b).store_constant(at, value, type);
        return;
    }
    if (is_half(wide_kind(type))) {
        uint16_t bits = context.half_storage(value.low, type.representation());
        store_half_bits(at, b.integer(vir::Type::I32, bits), false, b);
        return;
    }
    if (is_extended(wide_kind(type))) {
        std::array<uint8_t, 16> bytes = {};
        context.write_floating(value, type.representation(), bytes.data());
        memcpy(&value.low, bytes.data(), 8);
        memcpy(&value.high, bytes.data() + 8, 8);
    }
    store_wide(at, b.integer(vir::Type::I64, static_cast<int64_t>(value.low)),
               b.integer(vir::Type::I64, static_cast<int64_t>(value.high)),
               false, b);
}

/* 2**bits as an x87 value (bits 62 and up), in a slot of its own */
Value Lowering::x87_power_of_two(uint32_t bits, FunctionBuilder &b)
{
    Value power = b.slot(16, 16);
    b.x87(vir::Type::Void, power, b.integer(vir::Type::I64, int64_t{1} << 62),
          vir::x87_operand(vir::X87Op::FromInt));
    for (uint32_t at = 62; at < bits; at++)
        b.x87(vir::Type::Void, power, power, vir::x87_operand(vir::X87Op::Add));
    return power;
}

/* [conv.double], [conv.fpint]: `value` of the scalar `from` as the x87 or
   binary128 object at `at` */
void Lowering::float_from_scalar(Value value, Scalar from, Value at,
                                 WideKind to, FunctionBuilder &b)
{
    bool floating = codegen::gen::scalar_is_float(from);
    bool is_signed = codegen::gen::scalar_is_signed(from);
    uint32_t size = codegen::gen::scalar_size(from);
    if (to == WideKind::X87) {
        if (floating) {
            b.x87(vir::Type::Void, at, value,
                  vir::x87_operand(vir::X87Op::FromFloat));
            return;
        }
        Value number = b.convert(value, from, Scalar::I64);
        b.x87(vir::Type::Void, at, number,
              vir::x87_operand(vir::X87Op::FromInt));
        if (is_signed || size != 8)
            return;
        /* (the top bit set: it was read as negative, 2**64 less) */
        codegen::gen::Label negative = b.label();
        codegen::gen::Label joined = b.label();
        Value zero = b.integer(vir::Type::I64, 0);
        b.branch_if(b.compare(Compare::Lt, number, zero, true), negative,
                    joined);
        b.place(negative);
        b.x87(vir::Type::Void, at, x87_power_of_two(64, b),
              vir::x87_operand(vir::X87Op::Add));
        b.branch(joined);
        b.place(joined);
        return;
    }
    WideOperand given = {.value = value, .scalar = from};
    Runtime helper = Runtime::Extendsftf2;
    if (from == Scalar::F64) {
        helper = Runtime::Extenddftf2;
    } else if (!floating && size <= 4) {
        Scalar promoted = Scalar::U32;
        helper = Runtime::Floatunsitf;
        if (is_signed) {
            promoted = Scalar::I32;
            helper = Runtime::Floatsitf;
        }
        given = {.value = b.convert(value, from, promoted), .scalar = promoted};
    } else if (!floating) {
        helper = Runtime::Floatunditf;
        if (is_signed)
            helper = Runtime::Floatditf;
    }
    wide_result(helper, {&given, 1}, at, to, b);
}

/* ... the object's value as the scalar `to` */
Value Lowering::float_to_scalar(Value from, WideKind kind, Scalar to,
                                FunctionBuilder &b)
{
    bool floating = codegen::gen::scalar_is_float(to);
    bool is_signed = codegen::gen::scalar_is_signed(to);
    uint32_t size = codegen::gen::scalar_size(to);
    if (kind == WideKind::Binary128) {
        WideOperand given = {.kind = kind, .value = from};
        Runtime helper = Runtime::Fixunstfsi;
        Scalar held = Scalar::U32;
        if (to == Scalar::F32 || to == Scalar::F64) {
            helper = Runtime::Trunctfsf2;
            if (to == Scalar::F64)
                helper = Runtime::Trunctfdf2;
            held = to;
        } else if (size == 8) {
            helper = Runtime::Fixunstfdi;
            held = to;
            if (is_signed)
                helper = Runtime::Fixtfdi;
        } else if (is_signed) {
            helper = Runtime::Fixtfsi;
            held = Scalar::I32;
        }
        return b.convert(wide_call(helper, {&given, 1}, held, b), held, to);
    }
    Value scratch = b.slot(16, 16);
    if (floating)
        return b.x87(codegen::gen::scalar_type(to), from, scratch,
                     vir::x87_operand(vir::X87Op::ToFloat));
    if (to == Scalar::U64) {
        /* (fistp is signed: from 2**63 up, convert x - 2**63 and add it
           back) */
        Value half = x87_power_of_two(63, b);
        Value lower = b.x87(vir::Type::I64, from, scratch,
                            vir::x87_operand(vir::X87Op::ToInt, 8));
        Value shifted = b.slot(16, 16);
        b.copy(shifted, 16, from, 16, 16);
        b.x87(vir::Type::Void, shifted, half,
              vir::x87_operand(vir::X87Op::Subtract));
        Value upper = b.x87(vir::Type::I64, shifted, scratch,
                            vir::x87_operand(vir::X87Op::ToInt, 8));
        upper = b.binary(
            Binary::Add, upper,
            b.integer(vir::Type::I64, static_cast<int64_t>(uint64_t{1} << 63)),
            false, false);
        Value above =
            b.x87(vir::Type::I32, from, half,
                  vir::x87_operand(vir::X87Op::Compare,
                                   static_cast<uint32_t>(Compare::Ge)));
        Value mask =
            b.binary(Binary::Sub, b.integer(vir::Type::I64, 0),
                     b.convert(above, Scalar::U32, Scalar::U64), false, false);
        Value kept = b.binary(Binary::Xor, mask, b.integer(vir::Type::I64, -1),
                              false, false);
        return b.binary(
            Binary::Or, b.binary(Binary::And, upper, mask, false, false),
            b.binary(Binary::And, lower, kept, false, false), false, false);
    }
    /* (the widths fistp stores: SPEC-vir.md 7.6.3) */
    uint32_t width = 8;
    if (is_signed && size <= 2)
        width = 2;
    else if (size <= 2 || (is_signed && size == 4))
        width = 4;
    vir::Type result = vir::Type::I32;
    Scalar held = Scalar::I32;
    if (width == 8) {
        result = vir::Type::I64;
        held = Scalar::I64;
    }
    return b.convert(b.x87(result, from, scratch,
                           vir::x87_operand(vir::X87Op::ToInt, width)),
                     held, to);
}

/* [conv.bool]/1: not zero (a NaN is none) */
Value Lowering::float_truth(Value x, WideKind kind, FunctionBuilder &b)
{
    if (kind == WideKind::X87)
        return b.x87(vir::Type::I32, x, x, vir::x87_operand(vir::X87Op::Test));
    /* (every bit but the sign) */
    Value high = b.binary(Binary::Shl, wide_word(x, 1, false, b),
                          b.integer(vir::Type::I64, 1), false, false);
    Value any =
        b.binary(Binary::Or, wide_word(x, 0, false, b), high, false, false);
    return b.compare(Compare::Ne, any, b.integer(vir::Type::I64, 0), false);
}

/* [conv.double], [conv.fpint]: between two objects, one of them or both of
   a floating-point type */
void Lowering::float_convert(Value out, WideKind to, Value x, WideKind from,
                             FunctionBuilder &b)
{
    Runtime helper = Runtime::Extendxftf2;
    bool is_signed = is_signed_wide(to) || is_signed_wide(from);
    if (is_int128(from)) {
        if (to == WideKind::Binary128) {
            helper = Runtime::Floatuntitf;
            if (is_signed)
                helper = Runtime::Floattitf;
        } else {
            helper = Runtime::Floatuntixf;
            if (is_signed)
                helper = Runtime::Floattixf;
        }
    } else if (is_int128(to)) {
        if (from == WideKind::Binary128) {
            helper = Runtime::Fixunstfti;
            if (is_signed)
                helper = Runtime::Fixtfti;
        } else {
            helper = Runtime::Fixunsxfti;
            if (is_signed)
                helper = Runtime::Fixxfti;
        }
    } else if (to == WideKind::X87) {
        helper = Runtime::Trunctfxf2;
    }
    WideOperand given = {.kind = from, .value = x};
    wide_result(helper, {&given, 1}, out, to, b);
}

/* [expr.mul], [expr.add] of two operands of one of the types */
void Lowering::float_binary(Expression e, Value out, FunctionBuilder &b)
{
    WideKind kind = wide_kind(e.type());
    Value x = wide_address(e.left(), b);
    Value y = wide_address(e.right(), b);
    BinaryOperator op = e.binary_operator();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract &&
        op != BinaryOperator::Multiply && op != BinaryOperator::Divide) {
        refuse(e.where(), "expr",
               "lowering this operator of a floating-point value");
        return;
    }
    float_arithmetic(op, kind, out, x, y, b);
}

/* the object at `out`: those at `x` and `y` added, subtracted, multiplied
   or divided */
void Lowering::float_arithmetic(BinaryOperator op, WideKind kind, Value out,
                                Value x, Value y, FunctionBuilder &b)
{
    Runtime helper = Runtime::Addtf3;
    vir::X87Op x87 = vir::X87Op::Add;
    if (op == BinaryOperator::Subtract) {
        helper = Runtime::Subtf3;
        x87 = vir::X87Op::Subtract;
    } else if (op == BinaryOperator::Multiply) {
        helper = Runtime::Multf3;
        x87 = vir::X87Op::Multiply;
    } else if (op == BinaryOperator::Divide) {
        helper = Runtime::Divtf3;
        x87 = vir::X87Op::Divide;
    }
    if (kind == WideKind::X87) {
        b.copy(out, 16, x, 16, 16);
        b.x87(vir::Type::Void, out, y, vir::x87_operand(x87));
        return;
    }
    std::array given = {WideOperand{.kind = kind, .value = x},
                        WideOperand{.kind = kind, .value = y}};
    wide_result(helper, {given.data(), 2}, out, kind, b);
}

/* [expr.unary.op]/8: the sign flipped */
void Lowering::float_negate(Value out, Value x, WideKind kind,
                            FunctionBuilder &b)
{
    if (kind == WideKind::X87) {
        b.x87(vir::Type::Void, out, x, vir::x87_operand(vir::X87Op::Negate));
        return;
    }
    Value high = b.binary(
        Binary::Xor, wide_word(x, 1, false, b),
        b.integer(vir::Type::I64, static_cast<int64_t>(uint64_t{1} << 63)),
        false, false);
    store_wide(out, wide_word(x, 0, false, b), high, false, b);
}

/* [expr.rel], [expr.eq] (a NaN is unordered: only != holds) */
Value Lowering::float_compare(Compare c, Value x, Value y, WideKind kind,
                              FunctionBuilder &b)
{
    if (is_half(kind))
        return half_compare(c, x, y, kind, b);
    if (kind == WideKind::X87)
        return b.x87(
            vir::Type::I32, x, y,
            vir::x87_operand(vir::X87Op::Compare, static_cast<uint32_t>(c)));
    /* (compiler-rt's answer compared with 0 as the operands are) */
    static constexpr std::array helpers = {Runtime::Eqtf2, Runtime::Netf2,
                                           Runtime::Lttf2, Runtime::Letf2,
                                           Runtime::Gttf2, Runtime::Getf2};
    std::array given = {WideOperand{.kind = kind, .value = x},
                        WideOperand{.kind = kind, .value = y}};
    Value result = wide_call(helpers[static_cast<size_t>(c)], {given.data(), 2},
                             Scalar::I32, b);
    return b.compare(c, result, b.integer(vir::Type::I32, 0), true);
}

/* the class of the number at `x`, the one bit of __builtin_isfpclass's
   mask: 1 a signaling NaN, 2 a quiet one; of a negative number 4 infinite,
   8 normal, 16 subnormal, 32 zero; of a positive one 64 zero, 128
   subnormal, 256 normal, 512 infinite */
Value Lowering::float_class(Value x, WideKind kind, FunctionBuilder &b)
{
    auto number = [&](uint64_t v) {
        return b.integer(vir::Type::I64, static_cast<int64_t>(v));
    };
    auto op = [&](Binary o, Value left, Value right) {
        return b.binary(o, left, right, false, false);
    };
    auto is = [&](Value left, Compare c, uint64_t right) {
        return b.compare(c, left, number(right), false);
    };
    Value low, high;
    if (is_half(kind)) {
        low = b.convert(half_bits(x, false, b), Scalar::U16, Scalar::U64);
        high = low;
    } else {
        low = wide_word(x, 0, false, b);
        high = wide_word(x, 1, false, b);
    }
    /* x87's integer bit and 63 of fraction in the low word, the sign and
       exponent below them; binary128's from the top of the high word */
    uint32_t sign_at = 15;
    uint64_t quiet = uint64_t{1} << 62;
    Value quiet_word = low;
    Value fraction = op(Binary::And, low, number(INT64_MAX));
    Value significand = low;
    Value exponent = op(Binary::And, high, number(0x7fff));
    uint64_t all_ones = 0x7fff;
    if (is_half(kind)) {
        /* (the sign, the exponent and the fraction in two bytes) */
        uint32_t fraction_bits = 10;
        all_ones = 0x1f;
        if (kind == WideKind::Bfloat) {
            fraction_bits = 7;
            all_ones = 0xff;
        }
        quiet = uint64_t{1} << (fraction_bits - 1);
        quiet_word = low;
        fraction =
            op(Binary::And, low, number((uint64_t{1} << fraction_bits) - 1));
        significand = fraction;
        exponent =
            op(Binary::And,
               b.binary(Binary::Shr, low, number(fraction_bits), false, false),
               number(all_ones));
    }
    if (kind == WideKind::Binary128) {
        sign_at = 63;
        quiet = uint64_t{1} << 47;
        quiet_word = high;
        fraction =
            op(Binary::Or, low, op(Binary::And, high, number(0xffffffffffff)));
        significand = fraction;
        exponent = op(Binary::And,
                      b.binary(Binary::Shr, high, number(48), false, false),
                      number(0x7fff));
    }
    Value negative = is(op(Binary::And, high, number(uint64_t{1} << sign_at)),
                        Compare::Ne, 0);
    Value most = is(exponent, Compare::Eq, all_ones);
    Value least = is(exponent, Compare::Eq, 0);
    Value empty = is(fraction, Compare::Eq, 0);
    Value nothing = is(significand, Compare::Eq, 0);
    Value quiet_bit =
        is(op(Binary::And, quiet_word, number(quiet)), Compare::Ne, 0);
    auto word = [&](uint32_t v) {
        return b.integer(vir::Type::I32, static_cast<int64_t>(v));
    };
    auto no = [&](Value flag) { return op(Binary::Xor, flag, word(1)); };
    /* `flag` times the bit of its sign */
    auto signed_class = [&](Value flag, uint32_t positive, uint32_t minus) {
        Value bit = op(Binary::Sub, word(positive),
                       op(Binary::Mul, negative, word(positive - minus)));
        return op(Binary::Mul, flag, bit);
    };
    Value nan = op(Binary::And, most, no(empty));
    Value made = op(Binary::Mul, op(Binary::And, nan, no(quiet_bit)), word(1));
    made = op(Binary::Or, made,
              op(Binary::Mul, op(Binary::And, nan, quiet_bit), word(2)));
    made = op(Binary::Or, made,
              signed_class(op(Binary::And, most, empty), 512, 4));
    made = op(Binary::Or, made,
              signed_class(op(Binary::And, no(most), no(least)), 256, 8));
    made = op(Binary::Or, made,
              signed_class(op(Binary::And, least, no(nothing)), 128, 16));
    return op(Binary::Or, made,
              signed_class(op(Binary::And, least, nothing), 64, 32));
}

/* the object at `out`: the magnitude of the one at `x`, the sign of the one
   at `sign` if there is one */
void Lowering::float_copy_sign(Value out, Value x, Optional<Value> sign,
                               WideKind kind, FunctionBuilder &b)
{
    if (is_half(kind)) {
        Value bits = b.binary(Binary::And, half_bits(x, false, b),
                              b.integer(vir::Type::I32, 0x7fff), false, false);
        if (sign)
            bits = b.binary(Binary::Or, bits,
                            b.binary(Binary::And, half_bits(*sign, false, b),
                                     b.integer(vir::Type::I32, 0x8000), false,
                                     false),
                            false, false);
        store_half_bits(out, bits, false, b);
        return;
    }
    uint32_t at = 15;
    if (kind == WideKind::Binary128)
        at = 63;
    Value mask =
        b.integer(vir::Type::I64, static_cast<int64_t>(uint64_t{1} << at));
    Value high =
        b.binary(Binary::Or, wide_word(x, 1, false, b), mask, false, false);
    high = b.binary(Binary::Xor, high, mask, false, false);
    if (sign)
        high = b.binary(Binary::Or, high,
                        b.binary(Binary::And, wide_word(*sign, 1, false, b),
                                 mask, false, false),
                        false, false);
    store_wide(out, wide_word(x, 0, false, b), high, false, b);
}

/* [impl.clang]: a builtin of an operand or a result VIR has no scalar of;
   none: not one of these */
Optional<Value> Lowering::float_builtin(Expression e, FunctionBuilder &b,
                                        Optional<Value> into)
{
    BuiltinId id = e.called().builtin();
    auto result = [&]() { return into.value_or(temporary(e.type(), b)); };
    ScratchFrame<Value> values(context.scratch);
    WideKind kind = WideKind::None;
    switch (id) {
    case BuiltinId::IsNan:
    case BuiltinId::IsInf:
    case BuiltinId::IsFinite:
    case BuiltinId::IsNormal:
    case BuiltinId::IsSubnormal:
    case BuiltinId::IsZero:
    case BuiltinId::IsSignaling:
    case BuiltinId::IsInfSign:
    case BuiltinId::Signbit:
    case BuiltinId::IsFpClass:
    case BuiltinId::FpClassify:
    case BuiltinId::IsGreater:
    case BuiltinId::IsGreaterEqual:
    case BuiltinId::IsLess:
    case BuiltinId::IsLessEqual:
    case BuiltinId::IsLessGreater:
    case BuiltinId::IsUnordered:
    case BuiltinId::Fabsl:
    case BuiltinId::CopySign:
        break;
    default:
        return none_value;
    }
    /* (the answers of fpclassify and the mask of isfpclass are int, the
       numbers of the type) */
    for (Expression argument : e.arguments())
        if (WideKind of = wide_kind(argument.type());
            is_extended(of) || is_half(of))
            kind = of;
    /* (before any operand is emitted: the scalar path evaluates them) */
    if (!is_extended(kind) && !is_half(kind))
        return none_value;
    for (Expression argument : e.arguments()) {
        if (WideKind of = wide_kind(argument.type());
            is_extended(of) || is_half(of))
            values.append(wide_address(argument, b));
        else
            values.append(expression(argument, b));
    }
    auto word = [&](uint32_t v) {
        return b.integer(vir::Type::I32, static_cast<int64_t>(v));
    };
    auto op = [&](Binary o, Value left, Value right) {
        return b.binary(o, left, right, false, false);
    };
    auto compared = [&](Compare c, Value x, Value y) {
        return float_compare(c, x, y, kind, b);
    };
    auto among = [&](Value of, uint32_t classes) {
        return b.compare(Compare::Ne, op(Binary::And, of, word(classes)),
                         word(0), false);
    };
    switch (id) {
    case BuiltinId::Fabsl: {
        Value out = result();
        float_copy_sign(out, values[0], none_value, kind, b);
        return out;
    }
    case BuiltinId::CopySign: {
        Value out = result();
        float_copy_sign(out, values[0], values[1], kind, b);
        return out;
    }
    case BuiltinId::IsGreater:
        return compared(Compare::Gt, values[0], values[1]);
    case BuiltinId::IsGreaterEqual:
        return compared(Compare::Ge, values[0], values[1]);
    case BuiltinId::IsLess:
        return compared(Compare::Lt, values[0], values[1]);
    case BuiltinId::IsLessEqual:
        return compared(Compare::Le, values[0], values[1]);
    case BuiltinId::IsLessGreater: {
        Value less = compared(Compare::Lt, values[0], values[1]);
        return op(Binary::Or, less,
                  compared(Compare::Gt, values[0], values[1]));
    }
    case BuiltinId::IsUnordered: {
        Value x_is_nan = compared(Compare::Ne, values[0], values[0]);
        return op(Binary::Or, x_is_nan,
                  compared(Compare::Ne, values[1], values[1]));
    }
    case BuiltinId::Signbit: {
        if (is_half(kind))
            return b.binary(Binary::Shr, half_bits(values[0], false, b),
                            word(15), false, false);
        uint32_t at = 15;
        if (kind == WideKind::Binary128)
            at = 63;
        Value bit = b.binary(Binary::Shr, wide_word(values[0], 1, false, b),
                             b.integer(vir::Type::I64, at), false, false);
        return b.convert(op(Binary::And, bit, b.integer(vir::Type::I64, 1)),
                         Scalar::U64, Scalar::I32);
    }
    case BuiltinId::FpClassify: {
        Value of = float_class(values[5], kind, b);
        /* (a NaN, an infinity, a normal number, a subnormal, a zero) */
        static constexpr std::array<uint32_t, 5> classes = {0x3, 0x204, 0x108,
                                                            0x90, 0x60};
        Value made = word(0);
        for (uint32_t i = 0; i < classes.size(); i++) {
            Value mask = op(Binary::Sub, word(0), among(of, classes[i]));
            made = op(Binary::Or, made, op(Binary::And, mask, values[i]));
        }
        return made;
    }
    default:
        break;
    }
    Value of = float_class(values[0], kind, b);
    switch (id) {
    case BuiltinId::IsNan:
        return among(of, 0x3);
    case BuiltinId::IsInf:
        return among(of, 0x204);
    case BuiltinId::IsFinite:
        return among(of, 0x1f8);
    case BuiltinId::IsNormal:
        return among(of, 0x108);
    case BuiltinId::IsSubnormal:
        return among(of, 0x90);
    case BuiltinId::IsZero:
        return among(of, 0x60);
    case BuiltinId::IsSignaling:
        return among(of, 0x1);
    case BuiltinId::IsInfSign:
        return op(Binary::Sub, among(of, 0x200), among(of, 0x4));
    default:
        break;
    }
    auto classes = constant(*std::next(e.arguments().begin()));
    if (!classes) {
        refuse(e.where(), "expr.call", "lowering a builtin of this type");
        return word(0);
    }
    return among(of, static_cast<uint32_t>(*classes));
}

/* [impl.clang]: __builtin_powi, a call of compiler-rt's (libgcc's) of the
   number's format */
Value Lowering::power_of_integer(Expression e, FunctionBuilder &b,
                                 Optional<Value> into)
{
    WideKind kind = wide_kind(e.type());
    auto argument = e.arguments().begin();
    Value x = expression(*argument, b);
    Value n = expression(*++argument, b);
    Scalar type = scalar_of(e.type()).value_or(Scalar::F64);
    codegen::gen::Signature signature;
    OwnedArray<Value> words;
    const char *name = "__powidf2";
    if (type == Scalar::F32 && kind == WideKind::None)
        name = "__powisf2";
    else if (kind == WideKind::X87)
        name = "__powixf2";
    else if (kind == WideKind::Binary128)
        name = "__powitf2";
    if (kind == WideKind::None) {
        signature.result(type);
        signature.parameter(type);
        words.append(b.to_piece(x, type));
    } else {
        Passing p = wide_passing(kind, false);
        signature.result(wide_passing(kind, true));
        signature.parameter(p);
        if (p.kind == Passing::Kind::Memory) {
            words.append(x);
        } else {
            std::array<Value, 4> pieces;
            b.load_pieces(p, x, 16, pieces.data());
            for (uint32_t i = 0; i < p.pieces; i++)
                words.append(pieces[i]);
        }
    }
    signature.parameter(Scalar::I32);
    words.append(b.to_piece(n, Scalar::I32));
    Symbol library = back_end.declared_function(name, strlen(name));
    Value callee = b.symbol_address(library.reference());
    if (kind == WideKind::None)
        return b.call(callee, signature, words.data(), words.size(), type,
                      true);
    Value out = into.value_or(temporary(e.type(), b));
    Passing whole = wide_passing(kind, true);
    std::array<Value, 4> pieces;
    b.call(callee, signature, words.data(), words.size(), &whole,
           pieces.data());
    b.store_pieces(whole, out, 16, pieces.data());
    return out;
}

/* a NaN of another string than a literal's: the C library's */
Value Lowering::wide_nan(Expression e, Value text, FunctionBuilder &b,
                         Optional<Value> into)
{
    WideKind kind = wide_kind(e.type());
    const char *name = "nanl";
    if (e.called().builtin() == BuiltinId::SignalingNan)
        name = "nansl";
    if (e.type().representation() == FundamentalType::Float128)
        name = "nanf128";
    Value out = into.value_or(temporary(e.type(), b));
    Passing whole = wide_passing(kind, true);
    codegen::gen::Signature signature;
    signature.result(whole);
    signature.parameter(Scalar::Ptr);
    Symbol library = back_end.declared_function(name, strlen(name));
    std::array<Value, 4> pieces;
    b.call(b.symbol_address(library.reference()), signature, &text, 1, &whole,
           pieces.data());
    b.store_pieces(whole, out, 16, pieces.data());
    return out;
}

} // namespace cplusplus::sema2

} // extern "C++"
