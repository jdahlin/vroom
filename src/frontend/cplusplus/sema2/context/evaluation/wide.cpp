/*
 * wide.cpp: [ext:gnu_int128] the values of __int128 (evaluator.h).
 *
 * An evaluation's result is 64 bits in a register; a value of a 128-bit
 * type has its other half in `high_half`, which the evaluation that made it
 * sets and which holds until the next.
 */
#include <math.h>
#include "common/constant-arithmetic.h"
#include "common/softfloat.h"
#include "evaluator.h"

namespace cplusplus::sema2
{

bool is_wide(Type type)
{
    FundamentalType which = type.representation();
    return which == FundamentalType::Int128 ||
           which == FundamentalType::UnsignedInt128;
}

/* 64 bits of a value of `type` in 128, sign-extended for a signed type */
static uint64_t extension(const Context &context, uint64_t value, Type type)
{
    if (context.is_signed(type.representation()) && value >> 63)
        return UINT64_MAX;
    return 0;
}

Evaluated Evaluator::wide(common::Int128 whole)
{
    auto bits = static_cast<common::UInt128>(whole);
    high_half = static_cast<uint64_t>(bits >> 64);
    return value(static_cast<uint64_t>(bits));
}

/* a value kept in 64 bits by a node of `type` */
Evaluated Evaluator::narrow(uint64_t bits, Type type)
{
    if (is_wide(type))
        high_half = extension(context, bits, type);
    return value(bits);
}

/* the whole value `evaluated`, just evaluated, of `type` */
common::Int128 Evaluator::whole(Evaluated evaluated, Type type) const
{
    uint64_t above = high_half;
    if (!is_wide(type))
        above = extension(context, evaluated.value, type);
    return static_cast<common::Int128>(
        static_cast<common::UInt128>(above) << 64 | evaluated.value);
}

/* the value just evaluated is one 64 bits hold */
bool Evaluator::fits(uint64_t value, Type type) const
{
    return !is_wide(type) || high_half == extension(context, value, type);
}

/* [conv.integral], [conv.fpint], [conv.bool]: to or from a 128-bit type */
Evaluated Evaluator::wide_conversion(Expression e, Evaluated operand)
{
    Type from = e.operand().type();
    Type to = e.type();
    FundamentalType which = to.representation();
    if (from.is_floating_point()) {
        double d = trunc(std::bit_cast<double>(operand.value));
        double low = 0;
        double limit = 0x1p128;
        if (context.is_signed(which)) {
            low = -0x1p127;
            limit = 0x1p127;
        }
        /* [conv.fpint]/1 */
        if (!(d >= low && d < limit))
            return operated(
                e,
                {.value = 0, .fault = OperationFault::OutOfRange, .exact = 0},
                operand.value);
        return wide(common::softfloat_to_integer_wrapping(
            common::softfloat_of_double(d)));
    }
    common::Int128 v = whole(operand, from);
    if (is_wide(to))
        return wide(v);
    if (which == FundamentalType::Bool)
        return value(static_cast<uint64_t>(v != 0));
    if (!to.is_floating_point())
        return value(context.integral_value(static_cast<uint64_t>(v), which));
    /* [conv.fpint]/2: rounded once, to the destination's format */
    int precision = 52;
    if (which == FundamentalType::Float)
        precision = 23;
    double rounded =
        common::softfloat_to_double(common::softfloat_of_integer_with_precision(
            v, context.is_signed(from.representation()), precision));
    return value(std::bit_cast<uint64_t>(rounded));
}

/* [expr.mul] to [expr.or]: an operand of a 128-bit type */
Evaluated Evaluator::wide_binary(Expression e, common::Int128 left,
                                 common::Int128 right)
{
    BinaryOperator op = e.binary_operator();
    FundamentalType type = e.left().type().representation();
    common::IntegerType format{.bits = context.width(type),
                               .is_signed = context.is_signed(type)};
    if (auto compared = comparison(op))
        return value(static_cast<uint64_t>(
            common::integer_compare(*compared, format.is_signed, left, right)));
    auto fault = [&](OperationFault what) {
        return operated(e, {.value = 0, .fault = what, .exact = 0},
                        static_cast<uint64_t>(right));
    };
    bool shift =
        op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight;
    if (shift) {
        bool is_signed = context.is_signed(e.right().type().representation());
        if (is_signed && right < 0)
            return fault(OperationFault::ShiftCountNegative);
        if (static_cast<common::UInt128>(right) >= format.bits)
            return fault(OperationFault::ShiftCountTooLarge);
    }
    if ((op == BinaryOperator::Divide || op == BinaryOperator::Remainder) &&
        right == 0)
        return fault(OperationFault::DivisionByZero);
    common::IntegerResult result =
        common::integer_operate(integer_operation(op), format, left, right);
    /* (a left shift never overflows, C++20 [expr.shift]/2) */
    if (result.trapped || (result.overflowed && !shift))
        return wide_overflow(e);
    /* (`e` has the left operand's type, a shift by a wide count too) */
    if (is_wide(e.type()))
        return wide(result.value);
    return value(static_cast<uint64_t>(result.value));
}

Evaluated Evaluator::wide_unary(Expression e, common::Int128 operand)
{
    common::IntegerOperation operation = common::IntegerOperation::Negate;
    switch (e.unary_operator()) {
    case UnaryOperator::Plus:
        return wide(operand);
    case UnaryOperator::Not:
        return value(static_cast<uint64_t>(operand == 0));
    case UnaryOperator::Complement:
        operation = common::IntegerOperation::Complement;
        break;
    case UnaryOperator::Minus:
        break;
    }
    FundamentalType type = e.type().representation();
    common::IntegerResult result = common::integer_operate(
        operation, {.bits = 128, .is_signed = context.is_signed(type)}, operand,
        0);
    if (result.overflowed)
        return wide_overflow(e);
    return wide(result.value);
}

/* [expr.pre]/4 (the value itself needs more than the 128 bits a note
   shows) */
Evaluated Evaluator::wide_overflow(Expression e)
{
    return stated(e, "the value is outside the range of representable values "
                     "of a 128-bit integer type");
}

} // namespace cplusplus::sema2
