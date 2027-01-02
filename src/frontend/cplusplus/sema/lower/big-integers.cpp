/*
 * big-integers.cpp: BigIntegerLowering's expressions.  The builtins are
 * big-integer-builtins.cpp's.
 */
module;

#include <stdint.h>
#include <stddef.h>
#include "common/big-integer.h"

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Scalar;
using codegen::gen::Value;
using codegen::gen::Words;

Words BigIntegerLowering::of(Value at, Type type) const
{
    uint64_t size = lowering.context.layout(type.atomic_value())->size;
    FundamentalType which = type.atomic_value().representation();
    return {.at = at,
            .count = static_cast<uint32_t>(size / 8),
            .is_signed = lowering.context.is_signed(which)};
}

Words BigIntegerLowering::number(Value value, Type type)
{
    if (lowering.is_wide(type))
        return of(value, type);
    return integers.number(value, *lowering.scalar_of(type));
}

void BigIntegerLowering::extend(Type type, Value at)
{
    integers.extend(of(at, type), lowering.context.width(
                                      type.atomic_value().representation()));
}

void BigIntegerLowering::store_constant(Value at, ConstantValue value,
                                        Type type)
{
    integers.store_constant(
        at, lowering.context.big_integer_of(value, type.representation()),
        of(at, type).count);
}

void BigIntegerLowering::binary(Expression e, Value at)
{
    const Binary op = *arithmetic_operator(e.binary_operator());
    Value x = lowering.wide_address(e.left(), b);
    Value y = lowering.wide_address(e.right(), b);
    if (op == Binary::Shl || op == Binary::Shr)
        y = integers.load(number(y, e.right().type()).at);
    integers.operation(op, at, of(x, e.type()), y);
}

void BigIntegerLowering::convert(Value out, Type to, Value from, Type type)
{
    if (type.is_integral() && to.is_integral()) {
        Words x = of(from, type);
        integers.widen(out, of(out, to).count, x);
    } else if (to.is_integral()) {
        integers.from_floating(of(out, to), from, lowering.wide_kind(type));
    } else {
        integers.to_floating(out, lowering.wide_kind(to), of(from, type));
    }
}

bool BigIntegerLowering::conversion(Expression e, Value at)
{
    Expression operand = e.operand();
    Type from = operand.type();
    if (lowering.is_wide(from)) {
        convert(at, e.type(), lowering.wide_address(operand, b), from);
        return true;
    }
    auto scalar = lowering.scalar_of(from);
    if (!scalar)
        return false;
    integers.from_scalar(of(at, e.type()), lowering.expression(operand, b),
                         *scalar);
    return true;
}

/* (literals, identities, copies and assignments are wide_value's) */
bool BigIntegerLowering::initialize(Expression e, Value at)
{
    uint32_t count = of(at, e.type()).count;
    switch (e.kind()) {
    case ExpressionKind::Conversion:
        return conversion(e, at);
    case ExpressionKind::Binary:
        binary(e, at);
        return true;
    case ExpressionKind::Unary: {
        Value x = lowering.wide_address(e.operand(), b);
        if (e.unary_operator() == UnaryOperator::Minus)
            integers.negate_where(at, x, integers.word(~uint64_t{0}), count);
        else if (e.unary_operator() == UnaryOperator::Complement)
            integers.complement(at, x, count);
        else
            b.copy(at, 8, x, 8, uint64_t{count} * 8);
        return true;
    }
    default:
        return false;
    }
}

} // namespace cplusplus::sema
} // extern "C++"
