/*
 * half-values.cpp: [ext:clang_float16] the lowering of _Float16 and __bf16.
 * VIR has no scalar of either, so (as of the types of wide.cpp) a value is
 * a two-byte object and an expression's value its address.  Arithmetic is
 * made in float and rounded once to the format: by arm64's instructions of
 * _Float16, else by compiler-rt's (libgcc's) functions.  Where clang
 * computes with excess precision ([impl.clang], x86-64 for
 * both, arm64 for __bf16) the operands that are themselves + - * / or
 * unary + - stay in float until something else needs the value.
 */
module;

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Runtime;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [impl.clang]: with AVX-512 FP16 a _Float16's arithmetic is
   the format's own */
bool Lowering::excess_precision(WideKind kind)
{
    if (kind == WideKind::Bfloat)
        return true;
    return kind == WideKind::Half &&
           back_end.target() == vir::Target::X8664linux &&
           !(building && back_end.has_x86_feature(*building, "avx512fp16"));
}

/* the 16 bits of the object at `at` */
Value Lowering::half_bits(Value at, bool is_volatile, FunctionBuilder &b)
{
    return b.load({.address = at,
                   .scalar = Scalar::U16,
                   .align = 2,
                   .is_volatile = is_volatile});
}

void Lowering::store_half_bits(Value at, Value bits, bool is_volatile,
                               FunctionBuilder &b)
{
    b.store({.address = at,
             .scalar = Scalar::U16,
             .align = 2,
             .is_volatile = is_volatile},
            bits);
}

/* the value at `at` exactly, as a float or a double */
Value Lowering::half_to_float(Value at, WideKind kind, Scalar to,
                              FunctionBuilder &b)
{
    Value value;
    if (kind == WideKind::Half &&
        back_end.target() == vir::Target::X8664linux) {
        WideOperand given = {.kind = kind, .value = at};
        value = wide_call(Runtime::Extendhfsf2, {&given, 1}, Scalar::F32, b);
    } else {
        Value held = half_bits(at, false, b);
        if (kind == WideKind::Half)
            return b.half_extend(held, codegen::gen::scalar_type(to));
        /* (__bf16 is a float's upper half) */
        value = b.bitcast(b.binary(Binary::Shl, held,
                                   b.integer(vir::Type::I32, 16), false, false),
                          vir::Type::F32);
    }
    return b.convert(value, Scalar::F32, to);
}

/* [conv.double]: the object at `out` given the float or double `value`
   rounded to its format, once */
void Lowering::half_from_float(Value out, WideKind kind, Value value,
                               Scalar from, FunctionBuilder &b)
{
    if (kind == WideKind::Half &&
        back_end.target() != vir::Target::X8664linux) {
        store_half_bits(out, b.half_round(value), false, b);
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
    wide_result(helper, {&given, 1}, out, kind, b);
}

/* [conv.fpint]: an integer of `from` as the object; as clang, through
   float, except to __bf16 on arm64, through double (which holds every
   32-bit integer) */
void Lowering::half_from_integer(Value out, WideKind kind, Value value,
                                 Scalar from, FunctionBuilder &b)
{
    Scalar via = Scalar::F32;
    if (kind == WideKind::Bfloat &&
        back_end.target() != vir::Target::X8664linux)
        via = Scalar::F64;
    half_from_float(out, kind, b.convert(value, from, via), via, b);
}

/* [conv.double], [conv.fpint]: between an object of a _Float16 or __bf16
   and one of another of the types held as objects */
void Lowering::half_convert(Value out, WideKind to, Value x, WideKind from,
                            FunctionBuilder &b)
{
    if (is_half(from)) {
        Value value = half_to_float(x, from, Scalar::F32, b);
        wide_from_scalar(value, Scalar::F32, out, to, b);
        return;
    }
    if (is_int128(from)) {
        half_from_float(out, to, wide_to_scalar(x, from, Scalar::F32, b),
                        Scalar::F32, b);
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
    wide_result(helper, {&given, 1}, out, to, b);
}

/* + - * / or unary + - of the type, whose value clang keeps in float */
bool excess_operation(Expression e)
{
    if (e.kind() == ExpressionKind::Unary)
        return e.unary_operator() == UnaryOperator::Plus ||
               e.unary_operator() == UnaryOperator::Minus;
    if (e.kind() != ExpressionKind::Binary)
        return false;
    BinaryOperator op = e.binary_operator();
    return op == BinaryOperator::Add || op == BinaryOperator::Subtract ||
           op == BinaryOperator::Multiply || op == BinaryOperator::Divide;
}

bool Lowering::keeps_excess(Expression e)
{
    return excess_precision(wide_kind(e.type())) && excess_operation(e);
}

/* the float an operand of an operation of the type stands for */
Value Lowering::half_operand(Expression e, FunctionBuilder &b)
{
    if (assignment && assignment->operand == e && assignment->right_float)
        return *assignment->right_float;
    if (!keeps_excess(e) || (common && common->operand == e))
        return half_to_float(wide_address(e, b), wide_kind(e.type()),
                             Scalar::F32, b);
    if (e.kind() == ExpressionKind::Binary)
        return half_arithmetic(e, b);
    Value value = half_operand(e.operand(), b);
    if (e.unary_operator() == UnaryOperator::Minus)
        return b.negate(value);
    return value;
}

/* [expr.mul], [expr.add] of two operands of the type, in float */
Value Lowering::half_arithmetic(Expression e, FunctionBuilder &b)
{
    Binary op = Binary::Add;
    switch (e.binary_operator()) {
    case BinaryOperator::Add:
        break;
    case BinaryOperator::Subtract:
        op = Binary::Sub;
        break;
    case BinaryOperator::Multiply:
        op = Binary::Mul;
        break;
    case BinaryOperator::Divide:
        op = Binary::Div;
        break;
    default:
        refuse(e.where(), "expr",
               "lowering this operator of a floating-point value");
        break;
    }
    Value left = half_operand(e.left(), b);
    Value right = half_operand(e.right(), b);
    return b.binary(op, left, right, true, false);
}

/* [expr.unary.op]/8: the object at `out` the operand's negation, its sign
   flipped where the operation is made in the format itself */
void Lowering::half_negate(Expression e, Value out, FunctionBuilder &b)
{
    WideKind kind = wide_kind(e.type());
    if (excess_precision(kind)) {
        half_from_float(out, kind, half_operand(e, b), Scalar::F32, b);
        return;
    }
    Value bits = half_bits(wide_address(e.operand(), b), false, b);
    store_half_bits(out,
                    b.binary(Binary::Xor, bits,
                             b.integer(vir::Type::I32, 0x8000), false, false),
                    false, b);
}

/* [expr.rel], [expr.eq] */
Value Lowering::half_compare(Compare c, Value x, Value y, WideKind kind,
                             FunctionBuilder &b)
{
    Value left = half_to_float(x, kind, Scalar::F32, b);
    Value right = half_to_float(y, kind, Scalar::F32, b);
    return b.compare(c, left, right, true);
}

/* [conv.bool]/1: not zero (a NaN is none) */
Value Lowering::half_truth(Value x, FunctionBuilder &b)
{
    Value magnitude = b.binary(Binary::And, half_bits(x, false, b),
                               b.integer(vir::Type::I32, 0x7fff), false, false);
    return b.compare(Compare::Ne, magnitude, b.integer(vir::Type::I32, 0),
                     false);
}

} // namespace cplusplus::sema2

} // extern "C++"
