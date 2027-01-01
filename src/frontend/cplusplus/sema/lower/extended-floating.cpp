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
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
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
        wide(b).store_half_bits(at, b.integer(vir::Type::I32, bits), false);
        return;
    }
    if (is_extended(wide_kind(type))) {
        std::array<uint8_t, 16> bytes = {};
        context.write_floating(value, type.representation(), bytes.data());
        memcpy(&value.low, bytes.data(), 8);
        memcpy(&value.high, bytes.data() + 8, 8);
    }
    wide(b).store(
        at, b.integer(vir::Type::I64, static_cast<int64_t>(value.low)),
        b.integer(vir::Type::I64, static_cast<int64_t>(value.high)), false);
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
    wide(b).float_arithmetic(*arithmetic_operator(op), kind, out, x, y);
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
        return wide(b).compare(c, x, y, kind);
    };
    auto among = [&](Value of, uint32_t classes) {
        return b.compare(Compare::Ne, op(Binary::And, of, word(classes)),
                         word(0), false);
    };
    switch (id) {
    case BuiltinId::Fabsl: {
        Value out = result();
        wide(b).copy_sign(out, values[0], std::nullopt, kind);
        return out;
    }
    case BuiltinId::CopySign: {
        Value out = result();
        wide(b).copy_sign(out, values[0], values[1], kind);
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
            return b.binary(Binary::Shr, wide(b).half_bits(values[0], false),
                            word(15), false, false);
        uint32_t at = 15;
        if (kind == WideKind::Binary128)
            at = 63;
        Value bit = b.binary(Binary::Shr, wide(b).word(values[0], 1, false),
                             b.integer(vir::Type::I64, at), false, false);
        return b.convert(op(Binary::And, bit, b.integer(vir::Type::I64, 1)),
                         Scalar::U64, Scalar::I32);
    }
    case BuiltinId::FpClassify: {
        Value of = wide(b).float_class(values[5], kind);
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
    Value of = wide(b).float_class(values[0], kind);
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
        Passing p = wide(b).passing(kind, false);
        signature.result(wide(b).passing(kind, true));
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
    Passing whole = wide(b).passing(kind, true);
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
    Passing whole = wide(b).passing(kind, true);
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

} // namespace cplusplus::sema

} // extern "C++"
