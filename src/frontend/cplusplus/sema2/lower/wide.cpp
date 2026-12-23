/*
 * wide.cpp: the values held as 16-byte objects, an expression's value the
 * object's address: [ext:gnu_int128] __int128 and its unsigned type, and
 * the floating-point types of extended-floating.cpp.  VIR has no 128-bit
 * integer: one is two words.  The calls pass it in two integer registers
 * (Microsoft's: an argument by the address of a copy, a result in xmm0);
 * division and the floating-point conversions are compiler-rt's (libgcc's)
 * functions.
 */
#include "lowering.h"
#include "complex.h"
#include "vectors.h"

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Runtime;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [abi:calls] AAPCS64 and SysV x86-64 3.2.3: __int128 in two general
   registers (an even pair, AAPCS64 C.8), binary128 in one vector register,
   x87's long double in memory, a result in st(0) */
Passing Lowering::wide_passing(WideKind kind, bool result) const
{
    Passing out;
    out.kind = Passing::Kind::Registers;
    out.size = 16;
    out.align = 16;
    /* [abi:calls]: SysV x86-64 passes a _BitInt(65..128) as two eightbytes
       aligned as them, AAPCS64 as __int128; Microsoft's by the address of a
       copy, both ways */
    if (kind == WideKind::SignedBits || kind == WideKind::UnsignedBits) {
        if (back_end.windows()) {
            out.kind = Passing::Kind::Memory;
            /* (a result through a hidden pointer) */
            if (result)
                out.kind = Passing::Kind::Result;
            out.pieces = 0;
            return out;
        }
        if (context.is_x86_64())
            out.align = 8;
    }
    /* [abi:calls]: the low two bytes of a vector register */
    if (is_half(kind)) {
        out.size = out.align = 2;
        out.pieces = 1;
        out.classes[0] = vir::VirClassF32;
        return out;
    }
    if (kind == WideKind::Binary128 || (kind == WideKind::X87 && result)) {
        out.pieces = 1;
        out.classes[0] = vir::VirClassV128;
        out.x87 = kind == WideKind::X87;
        return out;
    }
    if (kind == WideKind::X87) {
        out.kind = Passing::Kind::Memory;
        out.pieces = 0;
        return out;
    }
    if (back_end.windows()) {
        if (result) {
            out.pieces = 1;
            out.classes[0] = vir::VirClassV128;
        } else {
            out.kind = Passing::Kind::Memory;
            out.pieces = 0;
        }
        return out;
    }
    out.pieces = 2;
    out.classes[0] = out.classes[1] = vir::VirClassInt;
    out.offsets[1] = 8;
    return out;
}

/* the word `i` of the object at `at` */
Value Lowering::wide_word(Value at, uint32_t i, bool is_volatile,
                          FunctionBuilder &b)
{
    return b.load({.address = b.offset(at, int64_t{i} * 8),
                   .scalar = Scalar::U64,
                   .align = 8,
                   .is_volatile = is_volatile});
}

void Lowering::store_wide(Value at, Value low, Value high, bool is_volatile,
                          FunctionBuilder &b)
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

Optional<uint32_t> Lowering::padded_width(Type type) const
{
    if (!type.is_integral())
        return none_value;
    FundamentalType which = type.atomic_value().representation();
    if (!is_bit_int(which))
        return none_value;
    uint32_t bits = bit_int_width(which);
    if (bits == 8 || bits == 16 || bits == 32 || bits == 64 || bits == 128)
        return none_value;
    return bits;
}

/* [ext:clang_bit_int]: the bits above the width, the sign's or zeros, as
   the arithmetic of the holder reads them */
Value Lowering::extended(Type type, Value value, FunctionBuilder &b)
{
    Scalar scalar = *scalar_of(type);
    bool is_signed = context.is_signed(type.representation());
    Value above = b.integer(vir::Type::I64, 64 - *padded_width(type));
    Value whole = b.convert(value, scalar, Scalar::U64);
    whole = b.binary(Binary::Shl, whole, above, false, false);
    whole = b.binary(Binary::Shr, whole, above, is_signed, false);
    return b.convert(whole, Scalar::U64, scalar);
}

/* ... of a wide one's object, whose high word holds the width's top */
void Lowering::extend_object(Type type, Value at, FunctionBuilder &b)
{
    bool is_signed = context.is_signed(type.representation());
    Value above = b.integer(vir::Type::I64, 128 - *padded_width(type));
    Value high = wide_word(at, 1, false, b);
    high = b.binary(Binary::Shl, high, above, false, false);
    high = b.binary(Binary::Shr, high, above, is_signed, false);
    b.store({.address = b.offset(at, 8), .scalar = Scalar::U64, .align = 8},
            high);
}

/* the address of an object holding the value of `e`, a glvalue's own */
Value Lowering::wide_address(Expression e, FunctionBuilder &b)
{
    if (!e.is_prvalue())
        return address(e, b);
    return expression(e, b);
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
Value Lowering::helper_call(Value callee, CheckedSpan<const WideOperand> given,
                            codegen::gen::Signature &call_shape,
                            Optional<Scalar> scalar, Optional<WideKind> result,
                            Optional<Value> out, FunctionBuilder &b)
{
    OwnedArray<Value> words;
    for (const WideOperand &operand : given) {
        if (operand.kind == WideKind::None) {
            call_shape.parameter(operand.scalar);
            words.append(b.to_piece(operand.value, operand.scalar));
            continue;
        }
        Passing p = wide_passing(helper_kind(operand.kind), false);
        call_shape.parameter(p);
        if (p.kind == Passing::Kind::Memory) {
            words.append(operand.value);
            continue;
        }
        std::array<Value, 4> pieces;
        b.load_pieces(p, operand.value, wide_bytes(operand.kind),
                      pieces.data());
        for (uint32_t i = 0; i < p.pieces; i++)
            words.append(pieces[i]);
    }
    if (!result)
        return b.call(callee, call_shape, words.data(), words.size(),
                      scalar.value_or(Scalar::I32), static_cast<bool>(scalar));
    Passing whole = wide_passing(helper_kind(*result), true);
    std::array<Value, 4> pieces;
    b.call(callee, call_shape, words.data(), words.size(), &whole,
           pieces.data());
    b.store_pieces(whole, *out, wide_bytes(*result), pieces.data());
    return *out;
}

/* ... one with a scalar result */
Value Lowering::wide_call(Runtime helper, CheckedSpan<const WideOperand> given,
                          Scalar scalar, FunctionBuilder &b)
{
    codegen::gen::Signature call_shape;
    if (back_end.windows())
        call_shape.microsoft();
    call_shape.result(scalar);
    Value callee = b.symbol_address(codegen::gen::runtime_reference(helper));
    return helper_call(callee, given, call_shape, scalar, none_value,
                       none_value, b);
}

/* ... one whose result is the object of `kind` at `out` */
void Lowering::wide_result(Runtime helper, CheckedSpan<const WideOperand> given,
                           Value out, WideKind kind, FunctionBuilder &b)
{
    codegen::gen::Signature call_shape;
    if (back_end.windows())
        call_shape.microsoft();
    Passing whole = wide_passing(helper_kind(kind), true);
    call_shape.result(whole);
    Value callee = b.symbol_address(codegen::gen::runtime_reference(helper));
    (void)helper_call(callee, given, call_shape, Scalar::I64, kind, out, b);
}

/* [conv.integral], [conv.fpint], [conv.bool]: `value` of the scalar `from`
   as the object of `to` at `at` */
void Lowering::wide_from_scalar(Value value, Scalar from, Value at, WideKind to,
                                FunctionBuilder &b)
{
    if (is_half(to)) {
        if (codegen::gen::scalar_is_float(from))
            half_from_float(at, to, value, from, b);
        else
            half_from_integer(at, to, value, from, b);
        return;
    }
    if (is_extended(to)) {
        float_from_scalar(value, from, at, to, b);
        return;
    }
    bool to_signed = is_signed_wide(to);
    if (codegen::gen::scalar_is_float(from)) {
        Runtime helper = Runtime::Fixunsdfti;
        if (to_signed && from == Scalar::F64)
            helper = Runtime::Fixdfti;
        else if (to_signed)
            helper = Runtime::Fixsfti;
        else if (from == Scalar::F32)
            helper = Runtime::Fixunssfti;
        std::array given = {WideOperand{.value = value, .scalar = from}};
        wide_result(helper, {given.data(), 1}, at, to, b);
        return;
    }
    Scalar extended = Scalar::U64;
    bool is_signed = codegen::gen::scalar_is_signed(from);
    if (is_signed)
        extended = Scalar::I64;
    Value low = b.convert(value, from, extended);
    Value high = b.integer(vir::Type::I64, 0);
    if (is_signed)
        high = b.binary(Binary::Shr, low, b.integer(vir::Type::I64, 63), true,
                        false);
    store_wide(at, low, high, false, b);
}

/* ... an object's value as the scalar `to`: the low word of an integral
   conversion, whether it is not zero for bool, the rounding of a
   conversion to a floating-point type */
Value Lowering::wide_to_scalar(Value from, WideKind kind, Scalar to,
                               FunctionBuilder &b)
{
    if (is_half(kind)) {
        if (to == Scalar::Bool)
            return half_truth(from, b);
        if (codegen::gen::scalar_is_float(to))
            return half_to_float(from, kind, to, b);
        return b.convert(half_to_float(from, kind, Scalar::F32, b), Scalar::F32,
                         to);
    }
    if (is_extended(kind)) {
        if (to == Scalar::Bool)
            return float_truth(from, kind, b);
        return float_to_scalar(from, kind, to, b);
    }
    if (codegen::gen::scalar_is_float(to)) {
        bool is_signed = is_signed_wide(kind);
        Runtime helper = Runtime::Floatuntidf;
        if (is_signed && to == Scalar::F64)
            helper = Runtime::Floattidf;
        else if (is_signed)
            helper = Runtime::Floattisf;
        else if (to == Scalar::F32)
            helper = Runtime::Floatuntisf;
        std::array given = {WideOperand{.kind = kind, .value = from}};
        return wide_call(helper, {given.data(), 1}, to, b);
    }
    Value low = wide_word(from, 0, false, b);
    if (to != Scalar::Bool)
        return b.convert(low, Scalar::U64, to);
    Value any =
        b.binary(Binary::Or, low, wide_word(from, 1, false, b), false, false);
    return b.compare(Compare::Ne, any, b.integer(vir::Type::I64, 0), false);
}

/* ... an object's value as an object of `to` */
void Lowering::wide_convert(Value out, WideKind to, Value x, WideKind from,
                            FunctionBuilder &b)
{
    if (to == from || (is_int128(to) && is_int128(from))) {
        b.copy(out, wide_bytes(to), x, wide_bytes(to), wide_bytes(to));
        return;
    }
    if (is_half(to) || is_half(from)) {
        half_convert(out, to, x, from, b);
        return;
    }
    float_convert(out, to, x, from, b);
}

/* [expr.shift]: the object at `x` shifted by `count` (an i32 of 0 to 127),
   without branches */
void Lowering::wide_shift(Value out, bool left, bool is_signed, Value x,
                          Value count, FunctionBuilder &b)
{
    auto word = [&](uint64_t value) {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    };
    auto op = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    Value low = wide_word(x, 0, false, b);
    Value high = wide_word(x, 1, false, b);
    Value by = b.convert(count, Scalar::I32, Scalar::U64);
    Value within = op(Binary::And, by, word(63));
    Value whole =
        b.compare(Compare::Ne, op(Binary::And, by, word(64)), word(0), false);
    Value rest = op(Binary::Sub, word(63), within);
    auto choose = [&](Value set, Value otherwise) {
        /* (all ones when whole) */
        Value mask = op(Binary::Sub, word(0),
                        b.convert(whole, Scalar::U32, Scalar::U64));
        return op(Binary::Or, op(Binary::And, set, mask),
                  op(Binary::And, otherwise,
                     op(Binary::Xor, mask, word(UINT64_MAX))));
    };
    if (left) {
        Value carried = op(Binary::Shr, op(Binary::Shr, low, word(1)), rest);
        Value shifted = op(Binary::Shl, low, within);
        Value upper = op(Binary::Or, op(Binary::Shl, high, within), carried);
        store_wide(out, choose(word(0), shifted), choose(shifted, upper), false,
                   b);
        return;
    }
    auto right = [&](Value v, Value n) {
        return b.binary(Binary::Shr, v, n, is_signed, false);
    };
    Value carried = op(Binary::Shl, op(Binary::Shl, high, word(1)), rest);
    Value shifted = right(high, within);
    Value lower = op(Binary::Or, op(Binary::Shr, low, within), carried);
    Value filled = word(0);
    if (is_signed)
        filled = right(high, word(63));
    store_wide(out, choose(shifted, lower), choose(filled, shifted), false, b);
}

/* [expr.mul] to [expr.or] of wide operands (the right one of a shift has
   its own type) */
void Lowering::wide_binary(Expression e, Value out, FunctionBuilder &b)
{
    if (WideKind kind = wide_kind(e.type()); is_half(kind)) {
        half_from_float(out, kind, half_arithmetic(e, b), Scalar::F32, b);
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
            count = wide_to_scalar(wide_address(e.right(), b), wide_kind(type),
                                   Scalar::I32, b);
        else
            count = b.convert(expression(e.right(), b), *scalar_of(type),
                              Scalar::I32);
        wide_shift(out, op == BinaryOperator::ShiftLeft, is_signed, x, count,
                   b);
        return;
    }
    Value y = wide_address(e.right(), b);
    wide_operation(e, op, is_signed, out, x, y, wide_kind(e.type()), b);
}

/* [expr.add], [expr.mul], [expr.bit.and]...: x op y of the two objects as
   the object at `out`; `at` is where a refusal is reported */
void Lowering::wide_operation(Expression at, BinaryOperator op, bool is_signed,
                              Value out, Value x, Value y, WideKind kind,
                              FunctionBuilder &b)
{
    if (op == BinaryOperator::Divide || op == BinaryOperator::Remainder) {
        Runtime helper = Runtime::Umodti3;
        if (op == BinaryOperator::Divide && is_signed)
            helper = Runtime::Divti3;
        else if (op == BinaryOperator::Divide)
            helper = Runtime::Udivti3;
        else if (is_signed)
            helper = Runtime::Modti3;
        std::array given = {
            WideOperand{.kind = WideKind::Signed128, .value = x},
            WideOperand{.kind = WideKind::Signed128, .value = y}};
        wide_result(helper, {given.data(), 2}, out, kind, b);
        return;
    }
    auto apply = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    auto carried = [&](Value l, Value than) {
        return b.convert(b.compare(Compare::Lt, l, than, false), Scalar::U32,
                         Scalar::U64);
    };
    Value xl = wide_word(x, 0, false, b), xh = wide_word(x, 1, false, b);
    Value yl = wide_word(y, 0, false, b), yh = wide_word(y, 1, false, b);
    Value low, high;
    switch (op) {
    case BinaryOperator::Add:
        low = apply(Binary::Add, xl, yl);
        high = apply(Binary::Add, apply(Binary::Add, xh, yh), carried(low, xl));
        break;
    case BinaryOperator::Subtract:
        low = apply(Binary::Sub, xl, yl);
        high = apply(Binary::Sub, apply(Binary::Sub, xh, yh), carried(xl, yl));
        break;
    case BinaryOperator::Multiply:
        low = apply(Binary::Mul, xl, yl);
        high = apply(Binary::Add, b.multiply_high(xl, yl, false),
                     apply(Binary::Add, apply(Binary::Mul, xl, yh),
                           apply(Binary::Mul, xh, yl)));
        break;
    case BinaryOperator::BitAnd:
        low = apply(Binary::And, xl, yl);
        high = apply(Binary::And, xh, yh);
        break;
    case BinaryOperator::BitOr:
        low = apply(Binary::Or, xl, yl);
        high = apply(Binary::Or, xh, yh);
        break;
    case BinaryOperator::BitXor:
        low = apply(Binary::Xor, xl, yl);
        high = apply(Binary::Xor, xh, yh);
        break;
    default:
        refuse(at.where(), "expr", "lowering this operator of an __int128");
        return;
    }
    store_wide(out, low, high, false, b);
}

/* [expr.rel], [expr.eq]: a comparison of two operands of the type */
Value Lowering::wide_compare(Compare c, Value x, Value y, Type operands,
                             FunctionBuilder &b)
{
    WideKind kind = wide_kind(operands);
    if (is_half(kind))
        return half_compare(c, x, y, kind, b);
    if (is_extended(kind))
        return float_compare(c, x, y, kind, b);
    bool is_signed = is_signed_wide(kind);
    auto apply = [&](Binary o, Value l, Value r) {
        return b.binary(o, l, r, false, false);
    };
    Value xl = wide_word(x, 0, false, b), xh = wide_word(x, 1, false, b);
    Value yl = wide_word(y, 0, false, b), yh = wide_word(y, 1, false, b);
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
    Value left = address(object, b);
    auto copy = [&](Value to, Value from, bool to_volatile,
                    bool from_volatile) {
        uint32_t size = wide_bytes(kind);
        if (!to_volatile && !from_volatile) {
            b.copy(to, size, from, size, size);
            return;
        }
        if (is_half(kind)) {
            store_half_bits(to, half_bits(from, from_volatile, b), to_volatile,
                            b);
            return;
        }
        Value low = wide_word(from, 0, from_volatile, b);
        Value high = wide_word(from, 1, from_volatile, b);
        store_wide(to, low, high, to_volatile, b);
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
        half_from_float(at, kind, *assignment->right_float, Scalar::F32, b);
        return true;
    }
    if (held) {
        b.copy(at, wide_bytes(kind), *held, wide_bytes(kind), wide_bytes(kind));
        return true;
    }
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
        store_wide_constant(at, e.value(), e.type(), b);
        return true;
    case ExpressionKind::VectorOperation:
        if (kind == WideKind::X87)
            return VectorLowering(*this, b).x87_scalar(e, at);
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
            b.copy(at, wide_bytes(kind), expression(operand, b),
                   context.layout(from)->alignment, wide_bytes(kind));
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
                half_from_float(at, kind, half_operand(operand, b), Scalar::F32,
                                b);
                return true;
            }
            if (WideKind given = wide_kind(from); given != WideKind::None) {
                wide_convert(at, kind, wide_address(operand, b), given, b);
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
            wide_from_scalar(expression(operand, b), *scalar, at, kind, b);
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
        /* (a constexpr variable's value needs no object) */
        if (e.operand().kind() == ExpressionKind::Name)
            if (auto variable = e.operand().named().as_variable();
                variable && variable->is_constexpr() &&
                !variable->type().as_reference() && !is_volatile &&
                variable->constant_state() == ConstantState::Constant) {
                /* (a _Float16's and a __bf16's is the value itself) */
                if (is_half(kind)) {
                    store_wide_constant(
                        at, ConstantValue::of(variable->constant_value()),
                        e.type(), b);
                    return true;
                }
                copy_constant(static_cast<uint32_t>(variable->constant_value()),
                              at, e.where(), b, wide_bytes(kind));
                return true;
            }
        if (!is_volatile)
            return false;
        Value from = address(e.operand(), b);
        if (is_half(kind)) {
            store_half_bits(at, half_bits(from, true, b), false, b);
            return true;
        }
        Value low = wide_word(from, 0, true, b);
        Value high = wide_word(from, 1, true, b);
        store_wide(at, low, high, false, b);
        return true;
    }
    case ExpressionKind::Binary:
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
                float_negate(at, x, kind, b);
            else
                b.copy(at, 16, x, 16, 16);
            return true;
        }
        Value low = wide_word(x, 0, false, b);
        Value high = wide_word(x, 1, false, b);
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
        store_wide(at, low, high, false, b);
        return true;
    }
    /* [expr.post.incr]/1: the value before */
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        b.copy(at, wide_bytes(kind), *last_old_left, wide_bytes(kind),
               wide_bytes(kind));
        return true;
    default:
        return false;
    }
    refuse(e.where(), "conv", "lowering this conversion");
    return true;
}

} // namespace cplusplus::sema2
