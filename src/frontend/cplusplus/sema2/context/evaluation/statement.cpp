/*
 * statement.cpp: the execution of a constexpr function's statements, and
 * its objects (evaluator.h).
 */
#include "evaluator.h"

namespace cplusplus::sema2
{

static EvaluationResult unsupported_statement(Location at, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at,
            .subclause = "expr.const",
            .what = what};
}

Evaluator::Flow Evaluator::execute(Statement s)
{
    if (++steps > step_limit)
        return {.done = true,
                .result =
                    unsupported_statement(s.where(), "so long an evaluation")};
    switch (s.kind()) {
    case StatementKind::Compound:
        for (Statement inner : s.statements()) {
            Flow flow = execute(inner);
            if (flow.done)
                return flow;
        }
        return {};
    case StatementKind::Return: {
        auto operand = s.operand();
        if (!operand)
            return {.done = true};
        /* [stmt.return]/2: a void function's operand is a void
           expression */
        if (operand->type().is_void())
            return {.done = true, .result = discard(*operand)};
        return {.done = true, .result = evaluate(*operand)};
    }
    case StatementKind::Declaration:
        for (Variable variable : s.variables()) {
            Flow flow = declare(variable, s.where());
            if (flow.done)
                return flow;
        }
        return {};
    case StatementKind::Expression:
        if (auto operand = s.operand()) {
            EvaluationResult result = discard(*operand);
            if (result.status != EvaluationStatus::Value)
                return {.done = true, .result = result};
        }
        return {};
    default:
        break;
    }
    return {.done = true,
            .result = unsupported_statement(
                s.where(), "the constant evaluation of this statement")};
}

/* [stmt.dcl]/2: an object of automatic storage duration, its lifetime
   beginning after its initialization ([basic.life]/1) */
Evaluator::Flow Evaluator::declare(Variable variable, Location at)
{
    Type type = variable.type();
    if (variable.storage_duration() != StorageDuration::Automatic ||
        !(type.is_integral() || type.is_enumeration() ||
          type.is_floating_point()))
        return {.done = true,
                .result = unsupported_statement(
                    at, "a variable of this kind in a constexpr function")};
    uint32_t slot = bindings->size();
    bindings->append({.variable = variable.index()});
    auto initializer = variable.initializer();
    if (!initializer)
        return {};
    EvaluationResult value = evaluate(*initializer);
    if (value.status != EvaluationStatus::Value)
        return {.done = true, .result = value};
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
    if (e.is_prvalue() || e.is_call())
        return evaluate(e);
    /* (a name's glvalue is not read: [expr.context]/2 aside, of a volatile
       one) */
    if (e.kind() == ExpressionKind::Name && !e.type().is_volatile())
        return {};
    return unsupported_statement(e.where(), "this discarded expression");
}

/* the value of an object of the current call; none of another variable */
Optional<EvaluationResult> Evaluator::read_local(Expression glvalue,
                                                 Variable variable)
{
    if (!bindings)
        return none_value;
    for (uint32_t i = frame_base; i < bindings->size(); i++) {
        Binding binding = (*bindings)[i];
        if (binding.variable != variable.index())
            continue;
        EvaluationResult failed{.status = EvaluationStatus::NotConstant,
                                .violation = Violation::NonConstantVariable,
                                .at = glvalue,
                                .variable = variable};
        if (variable.type().is_volatile())
            return failed;
        if (!binding.initialized) {
            failed.violation = Violation::OutsideLifetime;
            return failed;
        }
        return EvaluationResult{.value = binding.value};
    }
    return none_value;
}

} // namespace cplusplus::sema2
