/*
 * object.cpp: the objects of the active calls and their modification
 * (evaluator.h).
 */
#include "evaluator.h"
#include "../restore.h"

namespace cplusplus::sema2
{

static EvaluationResult unsupported_object(Location at, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at,
            .subclause = "expr.const",
            .what = what};
}

static EvaluationResult violation_of(Violation violation, Expression at,
                                     Variable variable)
{
    return {.status = EvaluationStatus::NotConstant,
            .violation = violation,
            .at = at,
            .variable = variable};
}

/* the current call's object of `variable`, if it has one */
Optional<uint32_t> Evaluator::object_of(Variable variable) const
{
    if (!bindings)
        return none_value;
    for (uint32_t i = frame_base; i < bindings->size(); i++)
        if ((*bindings)[i].variable == variable.index())
            return i;
    return none_value;
}

/* the value of the object in `slot`, read by `glvalue` */
EvaluationResult Evaluator::load(Expression glvalue, Variable variable,
                                 uint32_t slot)
{
    Binding binding = (*bindings)[slot];
    if (variable.type().is_volatile())
        return violation_of(Violation::NonConstantVariable, glvalue, variable);
    if (!binding.initialized)
        return violation_of(Violation::OutsideLifetime, glvalue, variable);
    return {.value = binding.value};
}

/* the object a glvalue designates, within a call: [expr.const]/5.16 lets it
   be modified when its lifetime began within the evaluation */
Evaluator::Located Evaluator::locate(Expression glvalue)
{
    switch (glvalue.kind()) {
    case ExpressionKind::Name: {
        auto variable = glvalue.named().as_variable();
        if (!variable)
            break;
        if (auto slot = object_of(*variable))
            return {.slot = slot, .variable = variable};
        return {.failure = {.status = EvaluationStatus::NotConstant,
                            .violation = Violation::Modification,
                            .at = glvalue}};
    }
    case ExpressionKind::Assignment:
        return assign(glvalue);
    case ExpressionKind::Comma: {
        EvaluationResult left = discard(glvalue.left());
        if (left.status != EvaluationStatus::Value)
            return {.failure = left};
        return locate(glvalue.right());
    }
    case ExpressionKind::Conditional: {
        EvaluationResult condition = evaluate(glvalue.condition());
        if (condition.status != EvaluationStatus::Value)
            return {.failure = condition};
        if (condition.value)
            return locate(glvalue.if_true());
        return locate(glvalue.if_false());
    }
    default:
        break;
    }
    return {.failure = unsupported_object(glvalue.where(),
                                          "an object of this kind in a "
                                          "constexpr function")};
}

/* [expr.ass]/1: "The right operand is sequenced before the left operand";
   /6: E1 of E1 op= E2 evaluated once */
Evaluator::Located Evaluator::assign(Expression assignment)
{
    Expression operand = assignment.assigned_operand();
    EvaluationResult right = evaluate(operand);
    if (right.status != EvaluationStatus::Value)
        return {.failure = right};
    Located object = locate(assignment.assigned_object());
    if (!object.slot)
        return object;
    Variable variable = *object.variable;
    if (variable.type().is_volatile())
        return {.failure =
                    violation_of(Violation::NonConstantVariable,
                                 assignment.assigned_object(), variable)};
    EvaluationResult value;
    {
        Binding old = (*bindings)[*object.slot];
        Restore<Optional<Assignment>> active(assigning);
        assigning = Assignment{.operand = operand,
                               .right = right.value,
                               .object = assignment.assigned_object(),
                               .variable = variable,
                               .slot = *object.slot};
        object.before = old.value;
        value = evaluate(assignment.assigned_value());
    }
    if (value.status != EvaluationStatus::Value)
        return {.failure = value};
    bindings->set(*object.slot, {.variable = variable.index(),
                                 .initialized = true,
                                 .value = value.value});
    return object;
}

/* [stmt.dcl]/2: an object of automatic storage duration, its lifetime
   beginning after its initialization ([basic.life]/1) */
Evaluator::Flow Evaluator::declare(Variable variable, Location at,
                                   bool initialize)
{
    Type type = variable.type();
    if (variable.storage_duration() != StorageDuration::Automatic ||
        !(type.is_integral() || type.is_enumeration() ||
          type.is_floating_point()))
        return {.jump = Jump::Done,
                .result = unsupported_object(at, "a variable of this kind in a "
                                                 "constexpr function")};
    uint32_t slot = bindings->size();
    bindings->append({.variable = variable.index()});
    auto initializer = variable.initializer();
    if (!initializer || !initialize)
        return {};
    EvaluationResult value = evaluate(*initializer);
    if (value.status != EvaluationStatus::Value)
        return {.jump = Jump::Done, .result = value};
    bindings->set(slot, {.variable = variable.index(),
                         .initialized = true,
                         .value = value.value});
    return {};
}

/* [stmt.expr]/1: "The expression is a discarded-value expression" */
EvaluationResult Evaluator::discard(Expression e)
{
    if (e.kind() == ExpressionKind::Conversion &&
        e.conversion() == ConversionKind::ToVoid)
        e = e.operand();
    if (e.kind() == ExpressionKind::Conditional &&
        (e.type().is_void() || !e.is_prvalue())) {
        EvaluationResult condition = evaluate(e.condition());
        if (condition.status != EvaluationStatus::Value)
            return condition;
        if (condition.value)
            return discard(e.if_true());
        return discard(e.if_false());
    }
    if (e.is_prvalue() || e.is_call())
        return evaluate(e);
    /* (a name's glvalue is not read: [expr.context]/2 aside, of a volatile
       one) */
    if (e.kind() == ExpressionKind::Name && !e.type().is_volatile())
        return {};
    if (e.kind() == ExpressionKind::Assignment && depth)
        return assign(e).failure;
    if (e.kind() == ExpressionKind::Comma) {
        EvaluationResult left = discard(e.left());
        if (left.status != EvaluationStatus::Value)
            return left;
        return discard(e.right());
    }
    if (e.kind() == ExpressionKind::Assignment)
        return evaluate(e);
    return unsupported_object(e.where(), "this discarded expression");
}

} // namespace cplusplus::sema2
