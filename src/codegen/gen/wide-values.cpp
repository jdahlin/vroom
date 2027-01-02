/*
 * wide-values.cpp: the values VIR has no scalar of (include/codegen/wide-values.h), for every front end.
 */
#include <algorithm>
#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>

#include "common/fail.h"
#include "codegen/wide-values.h"

import vir;

namespace codegen::gen
{

/* ---- objects and calls ---- */

Passing wide_passing(const PassingRules &rules, WideKind kind, bool result)
{
    Extended extended = Extended::Int128;
    if (is_half(kind))
        extended = Extended::Half;
    else if (kind == WideKind::X87)
        extended = Extended::X87;
    else if (kind == WideKind::Binary128)
        extended = Extended::Binary128;
    else if (kind == WideKind::SignedBits || kind == WideKind::UnsignedBits)
        extended = Extended::BitInt128;
    return rules.extended(extended, result);
}

/* the word `i` of the object at `at` */
Value WideValues::word(Value at, uint32_t i, bool is_volatile)
{
    return b.load({.address = b.offset(at, int64_t{i} * 8),
                   .scalar = Scalar::U64,
                   .align = 8,
                   .is_volatile = is_volatile});
}

void WideValues::store(Value at, Value low, Value high, bool is_volatile)
{
    b.store({.address = at,
             .scalar = Scalar::U64,
             .align = 8,
             .is_volatile = is_volatile},
            low);
    b.store({.address = b.offset(at, 8),
             .scalar = Scalar::U64,
             .align = 8,
             .is_volatile = is_volatile},
            high);
}

/* (the run-time's functions take a wide _BitInt as their __int128) */
static WideKind helper_kind(WideKind kind)
{
    if (kind == WideKind::SignedBits)
        return WideKind::Signed128;
    if (kind == WideKind::UnsignedBits)
        return WideKind::Unsigned128;
    return kind;
}

/* a call of a run-time helper of one or two arguments, objects or scalars,
   whose signature has its result */
Value WideValues::helper_call(Value callee, WideOperands given,
                              Signature &shape, std::optional<Scalar> scalar,
                              std::optional<WideKind> result,
                              std::optional<Value> out)
{
    common::vector<Value> words;
    Passing whole;
    if (result)
        whole = passing(helper_kind(*result), true);
    if (result && whole.kind == Passing::Kind::Result)
        words.push_back(*out);
    for (const WideOperand &operand : given) {
        if (operand.kind == WideKind::None) {
            shape.parameter(operand.scalar);
            words.push_back(b.to_piece(operand.value, operand.scalar));
            continue;
        }
        Passing p = passing(helper_kind(operand.kind), false);
        shape.parameter(p);
        if (p.kind == Passing::Kind::Memory) {
            words.push_back(operand.value);
            continue;
        }
        std::array<Value, 4> pieces;
        b.load_pieces(p, operand.value, wide_bytes(operand.kind),
                      pieces.data());
        for (uint32_t i = 0; i < p.pieces; i++)
            words.push_back(pieces[i]);
    }
    if (!result)
        return b.call(callee, shape, words.data(), words.size(),
                      scalar.value_or(Scalar::I32), scalar.has_value());
    std::array<Value, 4> pieces;
    b.call(callee, shape, words.data(), words.size(), &whole, pieces.data());
    if (whole.kind != Passing::Kind::Result)
        b.store_pieces(whole, *out, wide_bytes(*result), pieces.data());
    return *out;
}

/* ... one with a scalar result */
Value WideValues::call(Runtime helper, WideOperands given, Scalar scalar)
{
    Signature shape;
    if (rules.microsoft)
        shape.microsoft();
    shape.result(scalar);
    Value callee = b.symbol_address(runtime_reference(helper));
    return helper_call(callee, given, shape, scalar, std::nullopt,
                       std::nullopt);
}

/* ... one whose result is the object of `kind` at `out` */
void WideValues::call_into(Runtime helper, WideOperands given, Value out,
                           WideKind kind)
{
    Signature shape;
    if (rules.microsoft)
        shape.microsoft();
    Passing whole = passing(helper_kind(kind), true);
    shape.result(whole);
    Value callee = b.symbol_address(runtime_reference(helper));
    (void)helper_call(callee, given, shape, Scalar::I64, kind, out);
}

/* [conv.integral], [conv.fpint], [conv.bool]: `value` of the scalar `from`
   as the object of `to` at `at` */
void WideValues::from_scalar(Value value, Scalar from, Value at, WideKind to)
{
    if (is_half(to)) {
        if (scalar_is_float(from))
            half_from_float(at, to, value, from);
        else
            half_from_integer(at, to, value, from);
        return;
    }
    if (is_extended(to)) {
        float_from_scalar(value, from, at, to);
        return;
    }
    bool to_signed = is_signed_wide(to);
    if (scalar_is_float(from)) {
        Runtime helper = Runtime::Fixunsdfti;
        if (to_signed && from == Scalar::F64)
            helper = Runtime::Fixdfti;
        else if (to_signed)
            helper = Runtime::Fixsfti;
        else if (from == Scalar::F32)
            helper = Runtime::Fixunssfti;
        std::array given = {WideOperand{.value = value, .scalar = from}};
        call_into(helper, given, at, to);
        return;
    }
    Scalar extended = Scalar::U64;
    bool is_signed = scalar_is_signed(from);
    if (is_signed)
        extended = Scalar::I64;
    Value low = b.convert(value, from, extended);
    Value high = b.integer(vir::Type::I64, 0);
    if (is_signed)
        high = b.binary(Binary::Shr, low, b.integer(vir::Type::I64, 63), true,
                        false);
    store(at, low, high, false);
}

/* ... an object's value as the scalar `to`: the low word of an integral
   conversion, whether it is not zero for bool, the rounding of a
   conversion to a floating-point type */
Value WideValues::to_scalar(Value from, WideKind kind, Scalar to)
{
    if (is_half(kind)) {
        if (to == Scalar::Bool)
            return half_truth(from);
        if (scalar_is_float(to))
            return half_to_float(from, kind, to);
        return b.convert(half_to_float(from, kind, Scalar::F32), Scalar::F32,
                         to);
    }
    if (is_extended(kind)) {
        if (to == Scalar::Bool)
            return float_truth(from, kind);
        return float_to_scalar(from, kind, to);
    }
    if (scalar_is_float(to)) {
        bool is_signed = is_signed_wide(kind);
        Runtime helper = Runtime::Floatuntidf;
        if (is_signed && to == Scalar::F64)
            helper = Runtime::Floattidf;
        else if (is_signed)
            helper = Runtime::Floattisf;
        else if (to == Scalar::F32)
            helper = Runtime::Floatuntisf;
        std::array given = {WideOperand{.kind = kind, .value = from}};
        return call(helper, given, to);
    }
    Value low = word(from, 0, false);
    if (to != Scalar::Bool)
        return b.convert(low, Scalar::U64, to);
    Value any = b.binary(Binary::Or, low, word(from, 1, false), false, false);
    return b.compare(Compare::Ne, any, b.integer(vir::Type::I64, 0), false);
}

/* ... an object's value as an object of `to` */
void WideValues::convert(Value out, WideKind to, Value x, WideKind from)
{
    if (to == from || (is_int128(to) && is_int128(from))) {
        b.copy(out, wide_bytes(to), x, wide_bytes(to), wide_bytes(to));
        return;
    }
    if (is_half(to) || is_half(from)) {
        half_convert(out, to, x, from);
        return;
    }
    float_convert(out, to, x, from);
}

/* [expr.shift]: the object at `x` shifted by `count` (an i32 of 0 to 127) */
void WideValues::shift(Value out, bool left, bool is_signed, Value x,
                       Value count)
{
    auto [low, high] = b.shift_words(
        left, is_signed, {.low = word(x, 0, false), .high = word(x, 1, false)},
        count);
    store(out, low, high, false);
}

/* [expr.add], [expr.mul], [expr.bit.and]...: x op y of the two objects as
   the object at `out` */
void WideValues::operate(Binary op, bool is_signed, Value out, Value x, Value y,
                         WideKind kind)
{
    if (op == Binary::Div || op == Binary::Rem) {
        Runtime helper = Runtime::Umodti3;
        if (op == Binary::Div && is_signed)
            helper = Runtime::Divti3;
        else if (op == Binary::Div)
            helper = Runtime::Udivti3;
        else if (is_signed)
            helper = Runtime::Modti3;
        std::array given = {
            WideOperand{.kind = WideKind::Signed128, .value = x},
            WideOperand{.kind = WideKind::Signed128, .value = y}};
        call_into(helper, given, out, kind);
        return;
    }
    auto apply = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    auto carried = [&](Value l, Value than) {
        return b.convert(b.compare(Compare::Lt, l, than, false), Scalar::U32,
                         Scalar::U64);
    };
    Value xl = word(x, 0, false), xh = word(x, 1, false);
    Value yl = word(y, 0, false), yh = word(y, 1, false);
    Value low, high;
    switch (op) {
    case Binary::Add:
        low = apply(Binary::Add, xl, yl);
        high = apply(Binary::Add, apply(Binary::Add, xh, yh), carried(low, xl));
        break;
    case Binary::Sub:
        low = apply(Binary::Sub, xl, yl);
        high = apply(Binary::Sub, apply(Binary::Sub, xh, yh), carried(xl, yl));
        break;
    case Binary::Mul:
        low = apply(Binary::Mul, xl, yl);
        high = apply(Binary::Add, b.multiply_high(xl, yl, false),
                     apply(Binary::Add, apply(Binary::Mul, xl, yh),
                           apply(Binary::Mul, xh, yl)));
        break;
    case Binary::And:
        low = apply(Binary::And, xl, yl);
        high = apply(Binary::And, xh, yh);
        break;
    case Binary::Or:
        low = apply(Binary::Or, xl, yl);
        high = apply(Binary::Or, xh, yh);
        break;
    case Binary::Xor:
        low = apply(Binary::Xor, xl, yl);
        high = apply(Binary::Xor, xh, yh);
        break;
    default:
        VBUG("a shift of a wide value has its own count");
    }
    store(out, low, high, false);
}

bool WideValues::square_root(Value out, Value x, WideKind kind)
{
    if (kind == WideKind::X87) {
        b.x87(vir::Type::Void, out, x,
              vir::x87_operand(vir::X87Op::SquareRoot));
        return true;
    }
    if (!is_half(kind))
        return false;
    /* (a float's square root rounded again is the half's: 24 >= 2 * 11 + 2) */
    half_from_float(out, kind,
                    b.square_root(half_to_float(x, kind, Scalar::F32)),
                    Scalar::F32);
    return true;
}

/* [expr.unary.op]/8: -x of the object at `x` */
void WideValues::negate(Value out, Value x, WideKind kind)
{
    if (is_half(kind)) {
        store_half_bits(out,
                        b.binary(Binary::Xor, half_bits(x, false),
                                 b.integer(vir::Type::I32, 0x8000), false,
                                 false),
                        false);
        return;
    }
    if (is_extended(kind)) {
        float_negate(out, x, kind);
        return;
    }
    Value low = word(x, 0, false);
    Value high = word(x, 1, false);
    Value zero = b.integer(vir::Type::I64, 0);
    Value borrow = b.convert(b.compare(Compare::Ne, low, zero, false),
                             Scalar::U32, Scalar::U64);
    low = b.binary(Binary::Sub, zero, low, false, false);
    high =
        b.binary(Binary::Sub, b.binary(Binary::Sub, zero, high, false, false),
                 borrow, false, false);
    store(out, low, high, false);
}

/* [expr.unary.op]/10: ~x of an integer's object */
void WideValues::complement(Value out, Value x)
{
    Value low = word(x, 0, false);
    Value high = word(x, 1, false);
    Value ones = b.integer(vir::Type::I64, -1);
    store(out, b.binary(Binary::Xor, low, ones, false, false),
          b.binary(Binary::Xor, high, ones, false, false), false);
}

/* 2**bits as an x87 value (bits 62 and up), in a slot of its own */
Value WideValues::x87_power_of_two(uint32_t bits)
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
void WideValues::float_from_scalar(Value value, Scalar from, Value at,
                                   WideKind to)
{
    bool floating = scalar_is_float(from);
    bool is_signed = scalar_is_signed(from);
    uint32_t size = scalar_size(from);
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
        Label negative = b.label();
        Label joined = b.label();
        Value zero = b.integer(vir::Type::I64, 0);
        b.branch_if(b.compare(Compare::Lt, number, zero, true), negative,
                    joined);
        b.place(negative);
        b.x87(vir::Type::Void, at, x87_power_of_two(64),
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
    call_into(helper, {&given, &given + 1}, at, to);
}

/* ... the object's value as the scalar `to` */
Value WideValues::float_to_scalar(Value from, WideKind kind, Scalar to)
{
    bool floating = scalar_is_float(to);
    bool is_signed = scalar_is_signed(to);
    uint32_t size = scalar_size(to);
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
        return b.convert(call(helper, {&given, &given + 1}, held), held, to);
    }
    Value scratch = b.slot(16, 16);
    if (floating)
        return b.x87(scalar_type(to), from, scratch,
                     vir::x87_operand(vir::X87Op::ToFloat));
    if (to == Scalar::U64) {
        /* (fistp is signed: from 2**63 up, convert x - 2**63 and set the top
           bit.  One conversion, of what fits: another would raise "invalid") */
        Value above = b.convert(
            b.x87(vir::Type::I32, from, x87_power_of_two(63),
                  vir::x87_operand(vir::X87Op::Compare,
                                   static_cast<uint32_t>(Compare::Ge))),
            Scalar::U32, Scalar::U64);
        Value excess_half = b.binary(
            Binary::Shl, above, b.integer(vir::Type::I64, 62), false, false);
        Value top = b.binary(Binary::Shl, above, b.integer(vir::Type::I64, 63),
                             false, false);
        Value excess = b.slot(16, 16);
        b.x87(vir::Type::Void, excess, excess_half,
              vir::x87_operand(vir::X87Op::FromInt));
        b.x87(vir::Type::Void, excess, excess,
              vir::x87_operand(vir::X87Op::Add));
        Value rest = b.slot(16, 16);
        b.copy(rest, 16, from, 16, 16);
        b.x87(vir::Type::Void, rest, excess,
              vir::x87_operand(vir::X87Op::Subtract));
        Value converted = b.x87(vir::Type::I64, rest, scratch,
                                vir::x87_operand(vir::X87Op::ToInt, 8));
        return b.binary(Binary::Xor, converted, top, false, false);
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
Value WideValues::float_truth(Value x, WideKind kind)
{
    if (kind == WideKind::X87)
        return b.x87(vir::Type::I32, x, x, vir::x87_operand(vir::X87Op::Test));
    /* (every bit but the sign) */
    Value high = b.binary(Binary::Shl, word(x, 1, false),
                          b.integer(vir::Type::I64, 1), false, false);
    Value any = b.binary(Binary::Or, word(x, 0, false), high, false, false);
    return b.compare(Compare::Ne, any, b.integer(vir::Type::I64, 0), false);
}

/* [conv.double], [conv.fpint]: between two objects, one of them or both of
   a floating-point type */
void WideValues::float_convert(Value out, WideKind to, Value x, WideKind from)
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
    call_into(helper, {&given, &given + 1}, out, to);
}

/* the object at `out`: those at `x` and `y` added, subtracted, multiplied
   or divided */
void WideValues::float_arithmetic(Binary op, WideKind kind, Value out, Value x,
                                  Value y)
{
    Runtime helper = Runtime::Addtf3;
    vir::X87Op x87 = vir::X87Op::Add;
    if (op == Binary::Sub) {
        helper = Runtime::Subtf3;
        x87 = vir::X87Op::Subtract;
    } else if (op == Binary::Mul) {
        helper = Runtime::Multf3;
        x87 = vir::X87Op::Multiply;
    } else if (op == Binary::Div) {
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
    call_into(helper, given, out, kind);
}

/* [expr.unary.op]/8: the sign flipped */
void WideValues::float_negate(Value out, Value x, WideKind kind)
{
    if (kind == WideKind::X87) {
        b.x87(vir::Type::Void, out, x, vir::x87_operand(vir::X87Op::Negate));
        return;
    }
    Value high = b.binary(
        Binary::Xor, word(x, 1, false),
        b.integer(vir::Type::I64, static_cast<int64_t>(uint64_t{1} << 63)),
        false, false);
    store(out, word(x, 0, false), high, false);
}

/* [expr.rel], [expr.eq] (a NaN is unordered: only != holds) */
Value WideValues::float_compare(Compare c, Value x, Value y, WideKind kind)
{
    if (is_half(kind))
        return half_compare(c, x, y, kind);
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
    Value result = call(helpers[static_cast<size_t>(c)], given, Scalar::I32);
    return b.compare(c, result, b.integer(vir::Type::I32, 0), true);
}

/* the class of the number at `x`, the one bit of __builtin_isfpclass's
   mask: 1 a signaling NaN, 2 a quiet one; of a negative number 4 infinite,
   8 normal, 16 subnormal, 32 zero; of a positive one 64 zero, 128
   subnormal, 256 normal, 512 infinite */
Value WideValues::float_class(Value x, WideKind kind)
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
        low = b.convert(half_bits(x, false), Scalar::U16, Scalar::U64);
        high = low;
    } else {
        low = word(x, 0, false);
        high = word(x, 1, false);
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
    /* (x87's encodings without the integer bit that the exponent asks for are none of its numbers: a quiet NaN, as
       clang has them) */
    if (kind == WideKind::X87) {
        const Value is_invalid =
            op(Binary::And, no(least),
               is(op(Binary::And, low, number(uint64_t{1} << 63)), Compare::Eq,
                  0));
        most = op(Binary::Or, most, is_invalid);
        empty = op(Binary::And, empty, no(is_invalid));
        quiet_bit = op(Binary::Or, quiet_bit, is_invalid);
    }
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
void WideValues::copy_sign(Value out, Value x, std::optional<Value> sign,
                           WideKind kind)
{
    if (is_half(kind)) {
        Value bits = b.binary(Binary::And, half_bits(x, false),
                              b.integer(vir::Type::I32, 0x7fff), false, false);
        if (sign)
            bits = b.binary(Binary::Or, bits,
                            b.binary(Binary::And, half_bits(*sign, false),
                                     b.integer(vir::Type::I32, 0x8000), false,
                                     false),
                            false, false);
        store_half_bits(out, bits, false);
        return;
    }
    uint32_t at = 15;
    if (kind == WideKind::Binary128)
        at = 63;
    Value mask =
        b.integer(vir::Type::I64, static_cast<int64_t>(uint64_t{1} << at));
    Value high = b.binary(Binary::Or, word(x, 1, false), mask, false, false);
    high = b.binary(Binary::Xor, high, mask, false, false);
    if (sign)
        high = b.binary(
            Binary::Or, high,
            b.binary(Binary::And, word(*sign, 1, false), mask, false, false),
            false, false);
    store(out, word(x, 0, false), high, false);
}

/* the 16 bits of the object at `at` */
Value WideValues::half_bits(Value at, bool is_volatile)
{
    return b.load({.address = at,
                   .scalar = Scalar::U16,
                   .align = 2,
                   .is_volatile = is_volatile});
}

void WideValues::store_half_bits(Value at, Value bits, bool is_volatile)
{
    b.store({.address = at,
             .scalar = Scalar::U16,
             .align = 2,
             .is_volatile = is_volatile},
            bits);
}

/* the value at `at` exactly, as a float or a double */
Value WideValues::half_to_float(Value at, WideKind kind, Scalar to)
{
    Value value;
    if (kind == WideKind::Half && rules.target == vir::Target::X8664linux) {
        WideOperand given = {.kind = kind, .value = at};
        value = call(Runtime::Extendhfsf2, {&given, &given + 1}, Scalar::F32);
    } else {
        Value held = half_bits(at, false);
        if (kind == WideKind::Half)
            return b.half_extend(held, scalar_type(to));
        /* (__bf16 is a float's upper half) */
        value = b.bitcast(b.binary(Binary::Shl, held,
                                   b.integer(vir::Type::I32, 16), false, false),
                          vir::Type::F32);
    }
    return b.convert(value, Scalar::F32, to);
}

/* [conv.double]: the object at `out` given the float or double `value`
   rounded to its format, once */
void WideValues::half_from_float(Value out, WideKind kind, Value value,
                                 Scalar from)
{
    if (kind == WideKind::Half && rules.target != vir::Target::X8664linux) {
        store_half_bits(out, b.half_round(value), false);
        return;
    }
    Runtime helper = Runtime::Truncsfbf2;
    if (kind == WideKind::Half && from == Scalar::F64)
        helper = Runtime::Truncdfhf2;
    else if (kind == WideKind::Half)
        helper = Runtime::Truncsfhf2;
    else if (from == Scalar::F64)
        helper = Runtime::Truncdfbf2;
    WideOperand given = {.value = value, .scalar = from};
    call_into(helper, {&given, &given + 1}, out, kind);
}

/* [conv.fpint]: an integer of `from` as the object; as clang, through
   float, except to __bf16 on arm64, through double (which holds every
   32-bit integer) */
void WideValues::half_from_integer(Value out, WideKind kind, Value value,
                                   Scalar from)
{
    Scalar via = Scalar::F32;
    if (kind == WideKind::Bfloat && rules.target != vir::Target::X8664linux)
        via = Scalar::F64;
    half_from_float(out, kind, b.convert(value, from, via), via);
}

/* [conv.double], [conv.fpint]: between an object of a _Float16 or __bf16
   and one of another of the types held as objects */
void WideValues::half_convert(Value out, WideKind to, Value x, WideKind from)
{
    if (is_half(from)) {
        Value value = half_to_float(x, from, Scalar::F32);
        from_scalar(value, Scalar::F32, out, to);
        return;
    }
    if (is_int128(from)) {
        half_from_float(out, to, to_scalar(x, from, Scalar::F32), Scalar::F32);
        return;
    }
    Runtime helper = Runtime::Trunctfhf2;
    if (to == WideKind::Half && from == WideKind::X87)
        helper = Runtime::Truncxfhf2;
    else if (to == WideKind::Bfloat && from == WideKind::X87)
        helper = Runtime::Truncxfbf2;
    else if (to == WideKind::Bfloat)
        helper = Runtime::Trunctfbf2;
    WideOperand given = {.kind = from, .value = x};
    call_into(helper, {&given, &given + 1}, out, to);
}

/* [expr.rel], [expr.eq] */
Value WideValues::half_compare(Compare c, Value x, Value y, WideKind kind)
{
    Value left = half_to_float(x, kind, Scalar::F32);
    Value right = half_to_float(y, kind, Scalar::F32);
    return b.compare(c, left, right, true);
}

/* [conv.bool]/1: not zero (a NaN is none) */
Value WideValues::half_truth(Value x)
{
    Value magnitude = b.binary(Binary::And, half_bits(x, false),
                               b.integer(vir::Type::I32, 0x7fff), false, false);
    return b.compare(Compare::Ne, magnitude, b.integer(vir::Type::I32, 0),
                     false);
}

/* [expr.rel], [expr.eq]: a comparison of two operands of the kind */
Value WideValues::compare(Compare c, Value x, Value y, WideKind kind)
{
    if (is_half(kind))
        return half_compare(c, x, y, kind);
    if (is_extended(kind))
        return float_compare(c, x, y, kind);
    bool is_signed = is_signed_wide(kind);
    auto apply = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    Value xl = word(x, 0, false), xh = word(x, 1, false);
    Value yl = word(y, 0, false), yh = word(y, 1, false);
    if (c == Compare::Eq || c == Compare::Ne) {
        Value differs = apply(Binary::Or, apply(Binary::Xor, xl, yl),
                              apply(Binary::Xor, xh, yh));
        return b.compare(c, differs, b.integer(vir::Type::I64, 0), false);
    }
    Compare strict = Compare::Gt;
    if (c == Compare::Lt || c == Compare::Le)
        strict = Compare::Lt;
    Value above = b.compare(strict, xh, yh, is_signed);
    Value level = b.compare(Compare::Eq, xh, yh, false);
    Value below = b.compare(c, xl, yl, false);
    return apply(Binary::Or, above, apply(Binary::And, level, below));
}

/* ---- the classes of numbers ---- */

Value WideValues::less_or_greater(Value x, Value y, WideKind kind)
{
    Value less = compare(Compare::Lt, x, y, kind);
    return b.binary(Binary::Or, less, compare(Compare::Gt, x, y, kind), false,
                    false);
}

Value WideValues::unordered(Value x, Value y, WideKind kind)
{
    Value x_is_nan = compare(Compare::Ne, x, x, kind);
    return b.binary(Binary::Or, x_is_nan, compare(Compare::Ne, y, y, kind),
                    false, false);
}

/* whether the class `of` (float_class) is one of `classes` */
static Value is_among(FunctionBuilder &b, Value of, uint32_t classes)
{
    Value both = b.binary(Binary::And, of, b.integer(vir::Type::I32, classes),
                          false, false);
    return b.compare(Compare::Ne, both, b.integer(vir::Type::I32, 0), false);
}

/* (float_class's bits are __builtin_isfpclass's) */
Value WideValues::classification(NumberClass which, Value x, WideKind kind,
                                 uint32_t classes)
{
    if (which == NumberClass::Negative) {
        if (is_half(kind))
            return b.binary(Binary::Shr, half_bits(x, false),
                            b.integer(vir::Type::I32, 15), false, false);
        uint32_t at = 15;
        if (kind == WideKind::Binary128)
            at = 63;
        Value bit = b.binary(Binary::Shr, word(x, 1, false),
                             b.integer(vir::Type::I64, at), false, false);
        return b.convert(b.binary(Binary::And, bit,
                                  b.integer(vir::Type::I64, 1), false, false),
                         Scalar::U64, Scalar::I32);
    }
    Value of = float_class(x, kind);
    switch (which) {
    case NumberClass::Nan:
        return is_among(b, of, 0x3);
    case NumberClass::Infinite:
        return is_among(b, of, 0x204);
    case NumberClass::Finite:
        return is_among(b, of, 0x1f8);
    case NumberClass::Normal:
        return is_among(b, of, 0x108);
    case NumberClass::Subnormal:
        return is_among(b, of, 0x90);
    case NumberClass::Zero:
        return is_among(b, of, 0x60);
    case NumberClass::Signaling:
        return is_among(b, of, 0x1);
    case NumberClass::InfiniteSign: {
        Value positive = is_among(b, of, 0x200);
        return b.binary(Binary::Sub, positive, is_among(b, of, 0x4), false,
                        false);
    }
    default:
        return is_among(b, of, classes);
    }
}

Value WideValues::classify(const std::array<Value, 5> &answers, Value x,
                           WideKind kind)
{
    Value of = float_class(x, kind);
    /* (a NaN, an infinity, a normal number, a subnormal, a zero) */
    static constexpr std::array<uint32_t, 5> classes = {0x3, 0x204, 0x108, 0x90,
                                                        0x60};
    const Value zero = b.integer(vir::Type::I32, 0);
    Value made = zero;
    for (uint32_t i = 0; i < classes.size(); i++) {
        Value mask = b.binary(Binary::Sub, zero, is_among(b, of, classes[i]),
                              false, false);
        made = b.binary(Binary::Or, made,
                        b.binary(Binary::And, mask, answers[i], false, false),
                        false, false);
    }
    return made;
}

/* ---- bit-fields ---- */

/* a word at a time */
void WideValues::load_bit_field(Value out, uint32_t words, Value at,
                                BitSpan bits, bool is_volatile)
{
    Value above = b.integer(vir::Type::I64, 0);
    for (uint32_t k = 0; k < words; k++) {
        Value made = above;
        if (const uint32_t from = k * 64; from < bits.width) {
            const uint32_t width = std::min(bits.width - from, 64U);
            const uint32_t first = bits.shift + from;
            const bool is_last = from + width == bits.width;
            made = b.load_bits(b.offset(at, first / 8),
                               {.shift = first % 8,
                                .width = width,
                                .is_signed = bits.is_signed && is_last},
                               is_volatile);
            if (is_last && bits.is_signed)
                above = b.binary(Binary::Shr, made,
                                 b.integer(vir::Type::I64, 63), true, false);
        }
        b.store({.address = b.offset(out, int64_t{k} * 8),
                 .scalar = Scalar::U64,
                 .align = 8},
                made);
    }
}

void WideValues::store_bit_field(Value at, BitSpan bits, Value from,
                                 bool is_volatile)
{
    for (uint32_t k = 0; k * 64 < bits.width; k++) {
        const uint32_t first = bits.shift + k * 64;
        b.store_bits(
            b.offset(at, first / 8),
            {.shift = first % 8, .width = std::min(bits.width - k * 64, 64U)},
            word(from, k, false), is_volatile);
    }
}

} // namespace codegen::gen
