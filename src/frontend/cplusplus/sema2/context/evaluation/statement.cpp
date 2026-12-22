/*
 * statement.cpp: the execution of a constexpr function's statements
 * (evaluator.h).
 */
#include "evaluator.h"
#include "../restore.h"

namespace cplusplus::sema2
{

static EvaluationResult unsupported_statement(Location at, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = at,
            .subclause = "expr.const",
            .what = what};
}

Evaluator::Flow Evaluator::failed_flow(const EvaluationResult &result)
{
    return {.jump = Jump::Done, .result = result};
}

/* a block, whose objects end with it */
Evaluator::Flow Evaluator::block(Statement s)
{
    uint32_t mark = bindings->size();
    Flow flow;
    for (Statement inner : s.statements()) {
        flow = execute(inner);
        if (flow.jump != Jump::None)
            break;
    }
    return leave(mark, flow);
}

/* [stmt.if]/1: the first substatement if the condition yields true, else
   the second */
Evaluator::Flow Evaluator::selection(Statement s)
{
    uint32_t mark = bindings->size();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    if (flow.jump == Jump::None) {
        EvaluationResult condition = evaluate(s.condition());
        if (condition.status != EvaluationStatus::Value)
            flow = failed_flow(condition);
        else if (condition.value)
            flow = execute(s.then_statement());
        else if (auto second = s.else_statement())
            flow = execute(*second);
    }
    return leave(mark, flow);
}

/* [stmt.while], [stmt.do], [stmt.for] */
Evaluator::Flow Evaluator::iteration(Statement s)
{
    uint32_t mark = bindings->size();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    bool test = s.kind() != StatementKind::Do;
    while (flow.jump == Jump::None) {
        /* (each iteration is a step, of an empty body too) */
        if (++steps > step_limit) {
            flow = failed_flow(out_of_steps());
            break;
        }
        if (test) {
            if (auto condition = s.loop_condition()) {
                EvaluationResult holds = evaluate(*condition);
                if (holds.status != EvaluationStatus::Value) {
                    flow = failed_flow(holds);
                    break;
                }
                if (!holds.value)
                    break;
            }
        }
        test = true;
        flow = execute(s.body());
        if (flow.jump == Jump::Break) {
            flow = {};
            break;
        }
        if (flow.jump == Jump::Continue)
            flow = {};
        if (flow.jump == Jump::None) {
            if (auto increment = s.increment()) {
                EvaluationResult result = discard(*increment);
                if (result.status != EvaluationStatus::Value)
                    flow = failed_flow(result);
            }
        }
    }
    return leave(mark, flow);
}

/* [stmt.switch]/5: "control is passed to the statement following the
   matched case label" */
Evaluator::Flow Evaluator::switched(Statement s)
{
    uint32_t mark = bindings->size();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    if (flow.jump == Jump::None) {
        EvaluationResult condition = evaluate(*s.loop_condition());
        if (condition.status != EvaluationStatus::Value) {
            flow = failed_flow(condition);
        } else {
            Optional<Statement> matched;
            Optional<Statement> otherwise;
            auto visit = [&](Statement label) {
                auto value = label.case_value();
                if (!value)
                    otherwise = label;
                else if (*value == condition.value)
                    matched = label;
            };
            each_case(s.body(), visit);
            if (!matched)
                matched = otherwise;
            if (matched) {
                Restore<Optional<Statement>> outer(seeking);
                seeking = matched;
                flow = execute(s.body());
                if (flow.jump == Jump::Break)
                    flow = {};
            }
        }
    }
    return leave(mark, flow);
}

Evaluator::Flow Evaluator::execute(Statement s)
{
    /* (on the way to a case label: only the blocks and labels that may hold
       it are entered; a declaration passed over has an object with no
       value) */
    if (seeking && s.kind() != StatementKind::Compound &&
        s.kind() != StatementKind::Case) {
        if (s.kind() == StatementKind::Declaration)
            for (Variable variable : s.variables()) {
                Flow flow = declare(variable, s.where(), false);
                if (flow.jump != Jump::None)
                    return flow;
            }
        return {};
    }
    switch (s.kind()) {
    case StatementKind::Compound:
        /* (a switch's body keeps the objects it passed over) */
        if (seeking) {
            for (Statement inner : s.statements()) {
                Flow flow = execute(inner);
                if (flow.jump != Jump::None)
                    return flow;
            }
            return {};
        }
        return block(s);
    case StatementKind::Case:
        if (seeking && *seeking == s)
            seeking = none_value;
        return execute(s.labeled());
    default:
        break;
    }
    if (++steps > step_limit)
        return failed_flow(out_of_steps());
    switch (s.kind()) {
    case StatementKind::Return: {
        auto operand = s.operand();
        if (!operand)
            return {.jump = Jump::Done};
        /* [stmt.return]/2: a void function's operand is a void
           expression */
        if (operand->type().is_void())
            return failed_flow(discard(*operand));
        /* [stmt.return]/2: a class result initializes the caller's
           object */
        if (result_object) {
            Located object = designated(*result_object, *calling);
            if (!object.slot)
                return failed_flow(object.failure);
            return failed_flow(
                initialize(*object.slot, operand->type(), *operand));
        }
        if (returns_reference)
            return failed_flow(address(*operand));
        return failed_flow(evaluate(*operand));
    }
    case StatementKind::Declaration:
        for (Variable variable : s.variables()) {
            Flow flow = declare(variable, s.where(), true);
            if (flow.jump != Jump::None)
                return flow;
        }
        return {};
    case StatementKind::Expression:
        if (auto operand = s.operand()) {
            EvaluationResult result = discard(*operand);
            if (result.status != EvaluationStatus::Value)
                return failed_flow(result);
        }
        return {};
    case StatementKind::If:
        return selection(s);
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
        return iteration(s);
    case StatementKind::Switch:
        return switched(s);
    /* [expr.const]/5: a throw-expression is no core constant expression, so
       no handler is reached */
    case StatementKind::Try:
        return execute(s.body());
    case StatementKind::Break:
        return {.jump = Jump::Break};
    case StatementKind::Continue:
        return {.jump = Jump::Continue};
    /* [dcl.attr.fallthrough]: a null statement; [dcl.pre]/6: it declares
       nothing */
    case StatementKind::Fallthrough:
    case StatementKind::StaticAssert:
        return {};
    default:
        break;
    }
    return failed_flow(unsupported_statement(
        s.where(), "the constant evaluation of this statement"));
}

} // namespace cplusplus::sema2
