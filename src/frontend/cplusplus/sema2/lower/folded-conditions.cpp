/*
 * folded-conditions.cpp: [impl.clang] what the lowering does not evaluate at
 * run time, at every level: a condition whose value is constant, though the
 * program does not ask for a constant expression (the code of the branch not
 * taken is not made, nor are the functions only it names); and the objects
 * that are emitted though the value read from them was folded.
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
using codegen::gen::Value;

/* the value of a condition that has no side effect and is the same each
   time: its calls of constexpr functions evaluated, too.
   [meta.const.eval]: it is not manifestly constant-evaluated */
Optional<int64_t> Lowering::decided(Expression condition)
{
    Optional<int64_t> known = constant(condition);
    if (!known) {
        if (!scalar_of(condition.type()) || condition.type().as_pointer())
            return none_value;
        known =
            modelled_value(condition, conditions.evaluate_condition(condition));
    }
    /* (clang emits a function that is not inline when it is defined: what
       is defined after it is not known there) */
    if (known && !defined_after && lowered && !made_where_used(*lowered) &&
        !has_local_symbol(*lowered)) {
        Restore<Optional<Location>> after(defined_after, lowered->where());
        objects_named(condition);
    }
    return known;
}

/* the object of a variable whose value was folded */
void Lowering::variable_named(Variable v)
{
    if (defined_after &&
        (!v.is_defined() ||
         !context.precedes(*defined_after, v.definition_where())))
        return;
    if (auto symbol = variable_symbol(v))
        back_end.named(*symbol);
}

/* a value that is only branched on: of && and || the right operand is left
   out when it does not change the outcome */
Value Lowering::tested(Expression condition, FunctionBuilder &b)
{
    if (auto known = decided(condition))
        return b.integer(vir::Type::I32, static_cast<int64_t>(*known != 0));
    if (condition.kind() == ExpressionKind::Logical)
        return logical(condition, b, true);
    if (condition.kind() == ExpressionKind::Unary &&
        condition.unary_operator() == UnaryOperator::Not &&
        condition.operand().kind() == ExpressionKind::Logical)
        return b.compare(codegen::gen::Compare::Eq,
                         logical(condition.operand(), b, true),
                         b.integer(vir::Type::I32, 0), false);
    return expression(condition, b);
}

void Lowering::address_named(uint64_t address)
{
    ConstantAddress at = ConstantAddress::from_value(address);
    if (at.base() != ConstantAddress::Base::Variable)
        return;
    variable_named(*context.declaration(at.declaration()).as_variable());
}

/* the object of static storage duration a folded expression's glvalue is
   (part of) */
void Lowering::object_named(Expression glvalue)
{
    switch (glvalue.kind()) {
    case ExpressionKind::Name: {
        auto variable = glvalue.named().as_variable();
        if (!variable || variable->binding())
            return;
        if (!variable->type().as_reference()) {
            variable_named(*variable);
        } else if (variable->constant_state() == ConstantState::Constant) {
            address_named(variable->constant_value());
        }
        return;
    }
    case ExpressionKind::Member:
        object_named(glvalue.object());
        return;
    case ExpressionKind::Unary:
        /* [ext:gnu_complex]: a part of the complex object */
        if (glvalue.operand().type().as_complex())
            object_named(glvalue.operand());
        return;
    case ExpressionKind::Conversion:
        if (glvalue.operand().is_prvalue())
            objects_named(glvalue.operand());
        else
            object_named(glvalue.operand());
        return;
    case ExpressionKind::Indirection:
        objects_named(glvalue.operand());
        return;
    case ExpressionKind::Comma:
        object_named(glvalue.right());
        return;
    default:
        return;
    }
}

/* the value of a folded prvalue was not read by code: clang still names the
   objects of all but a whole const variable, whose value it knows */
void Lowering::objects_named(Expression folded)
{
    if (!back_end.is_unoptimized())
        return;
    switch (folded.kind()) {
    case ExpressionKind::LvalueToRvalue: {
        Expression read = folded.operand();
        while (read.kind() == ExpressionKind::Conversion &&
               read.conversion() == ConversionKind::Identity)
            read = read.operand();
        if (read.kind() != ExpressionKind::Name) {
            object_named(read);
            return;
        }
        auto variable = read.named().as_variable();
        if (variable && variable->type().as_pointer() &&
            variable->constant_state() == ConstantState::Constant)
            address_named(variable->constant_value());
        return;
    }
    case ExpressionKind::AddressOf:
        object_named(folded.operand());
        return;
    case ExpressionKind::Conversion:
        if (folded.operand().is_prvalue())
            objects_named(folded.operand());
        else
            object_named(folded.operand());
        return;
    case ExpressionKind::Unary:
        objects_named(folded.operand());
        return;
    case ExpressionKind::Aggregate:
        for (Expression element : folded.arguments())
            objects_named(element);
        return;
    case ExpressionKind::Binary:
        objects_named(folded.left());
        objects_named(folded.right());
        return;
    case ExpressionKind::Logical:
        if (decided(folded.left()))
            objects_named(folded.right());
        return;
    case ExpressionKind::Conditional:
        if (auto chosen = chosen_operand(folded))
            objects_named(*chosen);
        return;
    default:
        return;
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
