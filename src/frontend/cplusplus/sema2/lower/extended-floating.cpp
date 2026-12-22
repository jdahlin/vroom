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
#include <array>

#include "common/softfloat.h"
#include "lowering.h"

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Runtime;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* none: a type a scalar holds, or one not lowered */
WideKind Lowering::wide_kind(Type type) const
{
    FundamentalType which = type.representation();
    if (which == FundamentalType::Int128)
        return WideKind::Signed128;
    if (which == FundamentalType::UnsignedInt128)
        return WideKind::Unsigned128;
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
    bool is_signed = to == WideKind::Signed128 || from == WideKind::Signed128;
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
    Runtime helper = Runtime::Addtf3;
    vir::X87Op op = vir::X87Op::Add;
    switch (e.binary_operator()) {
    case BinaryOperator::Add:
        break;
    case BinaryOperator::Subtract:
        helper = Runtime::Subtf3;
        op = vir::X87Op::Subtract;
        break;
    case BinaryOperator::Multiply:
        helper = Runtime::Multf3;
        op = vir::X87Op::Multiply;
        break;
    case BinaryOperator::Divide:
        helper = Runtime::Divtf3;
        op = vir::X87Op::Divide;
        break;
    default:
        refuse(e.where(), "expr",
               "lowering this operator of a floating-point value");
        return;
    }
    if (kind == WideKind::X87) {
        b.copy(out, 16, x, 16, 16);
        b.x87(vir::Type::Void, out, y, vir::x87_operand(op));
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

} // namespace cplusplus::sema2
