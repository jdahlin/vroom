/*
 * bit-cast.cpp: [ext:clang_bit_cast] lowered: bytes of one type read as
 * another's.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* the operand whose bytes are read: of a scalar read from an object, that
   object (a volatile one is read as it is written) */
static Expression source_of(Expression operand)
{
    if (operand.kind() == ExpressionKind::LvalueToRvalue &&
        !operand.operand().type().is_volatile() &&
        !designated_bit_field(operand.operand()))
        return operand.operand();
    return operand;
}

void Lowering::bit_cast_object(Expression e, Value at, FunctionBuilder &b)
{
    Expression from = source_of(e.operand());
    ObjectLayout result = *context.layout(e.type());
    ObjectLayout source = *context.layout(from.type());
    if (!from.is_prvalue()) {
        b.copy(at, result.alignment, address(from, b), source.alignment,
               result.size);
        return;
    }
    if (from.type().as_class() || from.type().as_vector() ||
        is_wide(from.type())) {
        if (source.alignment <= result.alignment) {
            initialize_object(from, at, false, b);
            return;
        }
        Value held = temporary(from.type(), b);
        initialize_object(from, held, false, b);
        b.copy(at, result.alignment, held, source.alignment, result.size);
        return;
    }
    auto scalar = scalar_of(from.type());
    if (!scalar) {
        refuse(e.where(), "ext:clang_bit_cast",
               "lowering __builtin_bit_cast of this type");
        return;
    }
    b.store({.address = at, .scalar = *scalar, .align = result.alignment},
            expression(from, b));
}

Value Lowering::bit_cast(Expression e, FunctionBuilder &b)
{
    Expression from = source_of(e.operand());
    auto to = scalar_of(e.type());
    if (!to) {
        refuse(e.where(), "ext:clang_bit_cast",
               "lowering __builtin_bit_cast to this type");
        return b.integer(vir::Type::I32, 0);
    }
    ObjectLayout source = *context.layout(from.type());
    Value held;
    if (from.is_prvalue()) {
        held = b.slot(source.size, source.alignment, INT64_MIN,
                      slot_holds(from.type()));
        if (from.type().as_class() || from.type().as_vector() ||
            is_wide(from.type())) {
            initialize_object(from, held, false, b);
        } else if (auto scalar = scalar_of(from.type())) {
            b.store(
                {.address = held, .scalar = *scalar, .align = source.alignment},
                expression(from, b));
        } else {
            refuse(e.where(), "ext:clang_bit_cast",
                   "lowering __builtin_bit_cast of this type");
        }
    } else {
        held = address(from, b);
    }
    return b.load({.address = held, .scalar = *to, .align = source.alignment});
}

} // namespace cplusplus::sema2

} // extern "C++"
