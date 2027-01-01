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

namespace cplusplus::sema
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
        return wide(b).half_to_float(wide_address(e, b), wide_kind(e.type()),
                                     Scalar::F32);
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
        wide(b).half_from_float(out, kind, half_operand(e, b), Scalar::F32);
        return;
    }
    Value bits = wide(b).half_bits(wide_address(e.operand(), b), false);
    wide(b).store_half_bits(out,
                            b.binary(Binary::Xor, bits,
                                     b.integer(vir::Type::I32, 0x8000), false,
                                     false),
                            false);
}

} // namespace cplusplus::sema

} // extern "C++"
