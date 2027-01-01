/*
 * wide.cpp: the values held as 16-byte objects, an expression's value the
 * object's address: [ext:gnu_int128] __int128 and its unsigned type, and
 * the floating-point types of extended-floating.cpp.  VIR has no 128-bit
 * integer: one is two words.  The calls pass it in two integer registers
 * (Microsoft's: an argument by the address of a copy, a result in xmm0);
 * division and the floating-point conversions are compiler-rt's (libgcc's)
 * functions.
 */
module;

#include <array>
#include <stdint.h>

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

/* the operation of an operator that is no comparison */
Optional<Binary> arithmetic_operator(BinaryOperator op)
{
    switch (op) {
    case BinaryOperator::Multiply:
        return Binary::Mul;
    case BinaryOperator::Divide:
        return Binary::Div;
    case BinaryOperator::Remainder:
        return Binary::Rem;
    case BinaryOperator::Add:
        return Binary::Add;
    case BinaryOperator::Subtract:
        return Binary::Sub;
    case BinaryOperator::ShiftLeft:
        return Binary::Shl;
    case BinaryOperator::ShiftRight:
        return Binary::Shr;
    case BinaryOperator::BitAnd:
        return Binary::And;
    case BinaryOperator::BitXor:
        return Binary::Xor;
    case BinaryOperator::BitOr:
        return Binary::Or;
    default:
        return none_value;
    }
}

Optional<uint32_t> Lowering::padded_width(Type type) const
{
    if (!type.is_integral())
        return none_value;
    FundamentalType which = type.atomic_value().representation();
    if (!is_bit_int(which))
        return none_value;
    uint32_t bits = bit_int_width(which);
    if (bits % 64 == 0 || bits == 8 || bits == 16 || bits == 32)
        return none_value;
    return bits;
}

/* [ext:clang_bit_int]: the bits above the width, the sign's or zeros, as
   the arithmetic of the holder reads them */
Value Lowering::extended(Type type, Value value, FunctionBuilder &b)
{
    return extended(type, *padded_width(type), value, b);
}

/* ... its low `width` bits' value, as a bit-field of that width holds it */
Value Lowering::extended(Type type, uint32_t width, Value value,
                         FunctionBuilder &b)
{
    Scalar scalar = *scalar_of(type);
    bool is_signed = context.is_signed(type.representation());
    Value above = b.integer(vir::Type::I64, 64 - width);
    Value whole = b.convert(value, scalar, Scalar::U64);
    whole = b.binary(Binary::Shl, whole, above, false, false);
    whole = b.binary(Binary::Shr, whole, above, is_signed, false);
    return b.convert(whole, Scalar::U64, scalar);
}

/* ... of a wide one's object, whose high word holds the width's top */
void Lowering::extend_object(Type type, Value at, FunctionBuilder &b)
{
    if (is_big(wide_kind(type))) {
        BigIntegerLowering(*this, b).extend(type, at);
        return;
    }
    bool is_signed = context.is_signed(type.representation());
    Value above = b.integer(vir::Type::I64, 128 - *padded_width(type));
    Value high = wide(b).word(at, 1, false);
    high = b.binary(Binary::Shl, high, above, false, false);
    high = b.binary(Binary::Shr, high, above, is_signed, false);
    b.store({.address = b.offset(at, 8), .scalar = Scalar::U64, .align = 8},
            high);
}

/* the address of an object holding the value of `e`, a glvalue's own */
Value Lowering::wide_address(Expression e, FunctionBuilder &b)
{
    if (!e.is_prvalue())
        return accessed_address(e, b);
    return expression(e, b);
}

Value Lowering::wide_to_scalar(Value from, Type type, Scalar to,
                               FunctionBuilder &b)
{
    WideKind kind = wide_kind(type);
    if (is_big(kind))
        return BigIntegerLowering(*this, b).to_scalar(from, type, to);
    return wide(b).to_scalar(from, kind, to);
}

/* [expr.mul] to [expr.or] of wide operands (the right one of a shift has
   its own type) */
void Lowering::wide_binary(Expression e, Value out, FunctionBuilder &b)
{
    if (WideKind kind = wide_kind(e.type()); is_half(kind)) {
        wide(b).half_from_float(out, kind, half_arithmetic(e, b), Scalar::F32);
        return;
    }
    if (is_extended(wide_kind(e.type()))) {
        float_binary(e, out, b);
        return;
    }
    BinaryOperator op = e.binary_operator();
    bool is_signed = context.is_signed(e.type().representation());
    Value x = wide_address(e.left(), b);
    if (op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight) {
        Value count;
        Type type = e.right().type();
        if (is_wide(type))
            count = wide_to_scalar(wide_address(e.right(), b), type,
                                   Scalar::I32, b);
        else
            count = b.convert(expression(e.right(), b), *scalar_of(type),
                              Scalar::I32);
        wide(b).shift(out, op == BinaryOperator::ShiftLeft, is_signed, x,
                      count);
        return;
    }
    Value y = wide_address(e.right(), b);
    auto made = arithmetic_operator(op);
    if (!made) {
        refuse(e.where(), "expr", "lowering this operator of an __int128");
        return;
    }
    wide(b).operate(*made, is_signed, out, x, y, wide_kind(e.type()));
}

/* [expr.rel], [expr.eq]: a comparison of two operands of the type */
Value Lowering::wide_compare(Compare c, Value x, Value y, Type operands,
                             FunctionBuilder &b)
{
    WideKind kind = wide_kind(operands);
    if (is_big(kind))
        return BigIntegerLowering(*this, b).compare(c, x, y, operands);
    return wide(b).compare(c, x, y, kind);
}

/* [expr.ass]/1, /6: the right operand, then the object, then of E1 op= E2
   E1's value and the operation, made apart from the object until whole */
Value Lowering::assign_wide(Expression e, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    bool is_volatile = object.type().is_volatile();
    auto field = designated_bit_field(object);
    if (designates_bit_field(object) && !field) {
        refuse(e.where(), "class.bit",
               "lowering this assignment to a bit-field of an __int128");
        return b.integer(vir::Type::Ptr, 0);
    }
    WideKind kind = wide_kind(object.type());
    Value right;
    Optional<Value> right_float;
    /* (an operand kept in float is not rounded on the way) */
    if (e.compound_operator() && keeps_excess(e.assigned_operand()))
        right_float = half_operand(e.assigned_operand(), b);
    else
        right = expression(e.assigned_operand(), b);
    Value left = accessed_address(object, b);
    auto copy = [&](Value to, Value from, bool to_volatile,
                    bool from_volatile) {
        if (is_big(kind)) {
            BigIntegerLowering(*this, b).copy(object.type(), to, from,
                                              to_volatile, from_volatile);
            return;
        }
        uint32_t size = wide_bytes(kind);
        if (!to_volatile && !from_volatile) {
            b.copy(to, size, from, size, size);
            return;
        }
        if (is_half(kind)) {
            wide(b).store_half_bits(to, wide(b).half_bits(from, from_volatile),
                                    to_volatile);
            return;
        }
        Value low = wide(b).word(from, 0, from_volatile);
        Value high = wide(b).word(from, 1, from_volatile);
        wide(b).store(to, low, high, to_volatile);
    };
    Optional<Value> old_left;
    if (e.compound_operator()) {
        old_left = temporary(object.type(), b);
        if (field)
            load_wide_bit_field(*field, left, is_volatile, *old_left, b);
        else
            copy(*old_left, left, false, is_volatile);
    }
    Value made = temporary(object.type(), b);
    {
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left,
                                        .right_float = right_float});
        initialize_object(e.assigned_value(), made, false, b);
    }
    if (field)
        store_wide_bit_field(*field, left, made, is_volatile, b);
    else
        copy(left, made, is_volatile, false);
    last_old_left = old_left;
    return left;
}

/* [basic.def.odr]/4: a read of a variable usable in constant expressions,
   v or o.v, needs no object: its value is made at `at`; false: `e` reads no
   such variable */
bool Lowering::wide_constant_read(Expression e, Value at, FunctionBuilder &b)
{
    Expression named = e.operand();
    while (named.kind() == ExpressionKind::Comma)
        named = named.right();
    if (named.kind() != ExpressionKind::Name)
        return false;
    auto variable = named.named().as_variable();
    if (!variable || variable->type().as_reference() ||
        !variable->type().is_const())
        return false;
    /* (a value means that nothing before v does anything) */
    auto known = folding.evaluate(e);
    if (known.status != EvaluationStatus::Value)
        return false;
    store_wide_constant(at, known.value, e.type(), b);
    return true;
}

/* the value of the wide prvalue `e` made in the object at `at`; false: one
   any object is made by (initialize_object) */
bool Lowering::wide_value(Expression e, Value at, FunctionBuilder &b)
{
    if (e.kind() == ExpressionKind::Conversion &&
        e.operand().type().as_complex()) {
        ComplexLowering(*this, b).copy_part(e, at);
        return true;
    }
    /* (an assignment's operand and old value, held as objects) */
    Optional<Value> held;
    if (assignment && assignment->operand == e)
        held = assignment->right;
    else if (e.kind() == ExpressionKind::Assigned && assignment &&
             assignment->old_left)
        held = *assignment->old_left;
    else if (common && common->operand == e)
        held = common->value;
    WideKind kind = wide_kind(e.type());
    /* (one kept in float, needed as a value of its own: rounded) */
    if (assignment && assignment->operand == e && assignment->right_float) {
        wide(b).half_from_float(at, kind, *assignment->right_float,
                                Scalar::F32);
        return true;
    }
    ObjectLayout layout = *context.layout(e.type());
    if (held) {
        b.copy(at, layout.alignment, *held, layout.alignment, layout.size);
        return true;
    }
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        store_wide_constant(at, e.value(), e.type(), b);
        return true;
    /* [expr.const]/13: an immediate invocation's value */
    case ExpressionKind::Constant:
        store_wide_constant(at, e.constant(), e.type(), b);
        return true;
    case ExpressionKind::VectorOperation:
        if (e.type().is_int128() || is_extended(kind))
            return VectorLowering(*this, b).words_scalar(e, at);
        if (is_bit_int(e.type().representation()))
            return BigIntegerLowering(*this, b).elementwise(e, at);
        return kind == WideKind::Half &&
               VectorLowering(*this, b).half_scalar(e, at);
    case ExpressionKind::Conversion: {
        Expression operand = e.operand();
        Type from = operand.type();
        switch (e.conversion()) {
        case ConversionKind::Identity:
        case ConversionKind::Qualification:
        case ConversionKind::ToAtomic:
            initialize_object(operand, at, false, b);
            return true;
        /* [ext:gnu_vector_size]: a vector's bytes as an integer of its size */
        case ConversionKind::VectorBits:
            b.copy(at, layout.alignment, expression(operand, b),
                   context.layout(from)->alignment, layout.size);
            return true;
        case ConversionKind::IntegralPromotion:
        case ConversionKind::Integral:
        case ConversionKind::FloatingIntegral:
        case ConversionKind::FloatingPromotion:
        case ConversionKind::FloatingConversion: {
            /* (of a compound assignment to a __bf16 computed as _Float16:
               the operation's float rounded once) */
            if (kind == WideKind::Bfloat && wide_kind(from) == WideKind::Half &&
                keeps_excess(operand)) {
                wide(b).half_from_float(at, kind, half_operand(operand, b),
                                        Scalar::F32);
                return true;
            }
            if (is_big(kind) || is_big(wide_kind(from)))
                return BigIntegerLowering(*this, b).initialize(e, at);
            if (WideKind given = wide_kind(from); given != WideKind::None) {
                wide(b).convert(at, kind, wide_address(operand, b), given);
                return true;
            }
            Optional<Scalar> scalar = scalar_of(from);
            if (!scalar)
                break;
            /* (a constant integer is rounded to a _Float16 or __bf16 once,
               as clang folds it, not through float) */
            if (is_half(kind) && from.is_integral())
                if (auto known = constant(operand)) {
                    OperationValue made = context.converted_value(
                        ConstantValue::of(static_cast<uint64_t>(*known)),
                        from.atomic_value().representation(),
                        e.type().representation());
                    store_wide_constant(at, made.value, e.type(), b);
                    return true;
                }
            wide(b).from_scalar(expression(operand, b), *scalar, at, kind);
            return true;
        }
        default:
            break;
        }
        break;
    }
    case ExpressionKind::LvalueToRvalue: {
        bool is_volatile = e.operand().type().is_volatile();
        if (designates_bit_field(e.operand())) {
            if (auto field = designated_bit_field(e.operand()))
                load_wide_bit_field(*field, address(e.operand(), b),
                                    is_volatile, at, b);
            else
                refuse(e.where(), "class.bit",
                       "lowering this read of a bit-field of an __int128");
            return true;
        }
        if (!is_volatile && wide_constant_read(e, at, b))
            return true;
        if (!is_volatile)
            return false;
        Value from = accessed_address(e.operand(), b);
        if (is_half(kind)) {
            wide(b).store_half_bits(at, wide(b).half_bits(from, true), false);
            return true;
        }
        if (is_big(kind)) {
            BigIntegerLowering(*this, b).copy(e.type(), at, from, false, true);
            return true;
        }
        Value low = wide(b).word(from, 0, true);
        Value high = wide(b).word(from, 1, true);
        wide(b).store(at, low, high, false);
        return true;
    }
    case ExpressionKind::Binary:
        if (is_big(kind))
            return BigIntegerLowering(*this, b).initialize(e, at);
        wide_binary(e, at, b);
        return true;
    case ExpressionKind::Unary: {
        if (e.operand().type().as_complex()) {
            ComplexLowering(*this, b).copy_part(e, at);
            return true;
        }
        if (e.unary_operator() == UnaryOperator::Imag) {
            refuse(e.where(), "ext:gnu_complex",
                   "lowering __imag__ of a value of this type");
            return true;
        }
        if (is_big(kind))
            return BigIntegerLowering(*this, b).initialize(e, at);
        if (is_half(kind)) {
            if (e.unary_operator() == UnaryOperator::Minus)
                half_negate(e, at, b);
            else
                initialize_object(e.operand(), at, false, b);
            return true;
        }
        Value x = wide_address(e.operand(), b);
        if (is_extended(kind)) {
            if (e.unary_operator() == UnaryOperator::Minus)
                wide(b).float_negate(at, x, kind);
            else
                b.copy(at, 16, x, 16, 16);
            return true;
        }
        Value low = wide(b).word(x, 0, false);
        Value high = wide(b).word(x, 1, false);
        Value ones = b.integer(vir::Type::I64, -1);
        switch (e.unary_operator()) {
        case UnaryOperator::Plus:
            break;
        case UnaryOperator::Complement:
            low = b.binary(Binary::Xor, low, ones, false, false);
            high = b.binary(Binary::Xor, high, ones, false, false);
            break;
        case UnaryOperator::Minus: {
            Value zero = b.integer(vir::Type::I64, 0);
            Value borrow = b.convert(b.compare(Compare::Ne, low, zero, false),
                                     Scalar::U32, Scalar::U64);
            low = b.binary(Binary::Sub, zero, low, false, false);
            high = b.binary(Binary::Sub,
                            b.binary(Binary::Sub, zero, high, false, false),
                            borrow, false, false);
            break;
        }
        case UnaryOperator::Not:
        case UnaryOperator::Real:
        case UnaryOperator::Imag:
            refuse(e.where(), "expr.unary.op",
                   "lowering this operator of an __int128");
            return true;
        }
        wide(b).store(at, low, high, false);
        return true;
    }
    /* [expr.post.incr]/1: the value before */
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        b.copy(at, layout.alignment, *last_old_left, layout.alignment,
               layout.size);
        return true;
    default:
        return false;
    }
    refuse(e.where(), "conv", "lowering this conversion");
    return true;
}

} // namespace cplusplus::sema

} // extern "C++"
