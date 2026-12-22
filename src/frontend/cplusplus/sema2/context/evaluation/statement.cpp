/*
 * statement.cpp: the execution of a constexpr function's statements
 * (evaluator.h).
 */
#include "evaluator.h"

namespace cplusplus::sema2
{

/* [intro.execution]/5: an expression that is a full-expression: its
   temporaries end with it */
Evaluated Evaluator::full(Expression e)
{
    uint32_t mark = memory.top();
    Evaluated result = prvalue(e);
    if (!result || !end_full_expression(mark, e))
        return {};
    return result;
}

/* a block, whose objects end with it */
Evaluator::Flow Evaluator::block(Statement s)
{
    uint32_t mark = memory.top();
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
    uint32_t mark = memory.top();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    if (flow.jump == Jump::None) {
        Evaluated condition = full(s.condition());
        if (!condition)
            flow = failed();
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
    uint32_t mark = memory.top();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    bool test = s.kind() != StatementKind::Do;
    auto condition = s.loop_condition();
    auto increment = s.increment();
    Statement body = s.body();
    while (flow.jump == Jump::None) {
        /* (each iteration is a step, of an empty body too) */
        if (++steps > step_limit) {
            (void)out_of_steps();
            flow = failed();
            break;
        }
        if (test && condition) {
            Evaluated holds = full(*condition);
            if (!holds) {
                flow = failed();
                break;
            }
            if (!holds.value)
                break;
        }
        test = true;
        flow = execute(body);
        if (flow.jump == Jump::Break) {
            flow = {};
            break;
        }
        if (flow.jump == Jump::Continue)
            flow = {};
        if (flow.jump == Jump::None && increment) {
            uint32_t temporaries = memory.top();
            if (!discard(*increment) ||
                !end_full_expression(temporaries, *increment))
                flow = failed();
        }
    }
    return leave(mark, flow);
}

/* [stmt.switch]/5: "control is passed to the statement following the
   matched case label" */
Evaluator::Flow Evaluator::switched(Statement s)
{
    uint32_t mark = memory.top();
    Flow flow;
    if (auto init = s.init_statement())
        flow = execute(*init);
    if (flow.jump == Jump::None) {
        Evaluated condition = full(*s.loop_condition());
        if (!condition) {
            flow = failed();
        } else {
            /* (a case label's value is of 64 bits) */
            bool whole = fits(condition.value, s.loop_condition()->type());
            Optional<Statement> matched;
            Optional<Statement> otherwise;
            auto visit = [&](Statement label) {
                auto value = label.case_value();
                if (!value)
                    otherwise = label;
                else if (*value == condition.value && whole)
                    matched = label;
            };
            each_case(s.body(), visit);
            if (!matched)
                matched = otherwise;
            if (matched) {
                Restore<Optional<Statement>> outer(frame.seeking);
                frame.seeking = matched;
                flow = execute(s.body());
                if (flow.jump == Jump::Break)
                    flow = {};
            }
        }
    }
    return leave(mark, flow);
}

/* [stmt.dcl]/2: "Variables with automatic storage duration are initialized
   each time their declaration-statement is executed" */
Evaluator::Flow Evaluator::declare(Variable variable, Location at,
                                   bool initialized)
{
    Type type = variable.type();
    if (variable.storage_duration() != StorageDuration::Automatic) {
        /* [expr.const]/5: a variable of static storage duration that is
           usable in constant expressions is one without its declaration's
           execution ([ext:cxx23]: not before C++23) */
        if (variable.is_constexpr())
            return {};
        (void)unsupported(at, "expr.const",
                          "a static variable in a constexpr function");
        return failed();
    }
    auto init = variable.initializer();
    Evaluated made = make(at, type, variable.index());
    if (!made)
        return failed();
    uint32_t mark = memory.top();
    if (!initialized)
        return {};
    bool made_whole = true;
    if (init)
        made_whole = initialize(made.address(), type, *init, true);
    /* [dcl.init]/12: default-initialized */
    else if (frame.call)
        made_whole = default_initialize(made.address(), type, *frame.call);
    /* (a definition examined on its own, which no call constructs for:
       no claim) */
    else if (auto c = innermost_element(type).as_class();
             c && !c->has_trivial_default_constructor()) {
        (void)unsupported(at, "expr.const",
                          "a constructor in a definition without a call");
        return failed();
    }
    if (!made_whole)
        return failed();
    if (init && !end_full_expression(mark, *init))
        return failed();
    destroyed_later(made.address(), type);
    seal(made.address(), type);
    return {};
}

Evaluator::Flow Evaluator::returned(Statement s)
{
    auto operand = s.operand();
    if (!operand)
        return {.jump = Jump::Return};
    uint32_t mark = memory.top();
    Type type = operand->type();
    Evaluated result;
    /* [stmt.return]/2: a class result initializes the caller's object; a
       void function's operand is a void expression */
    if (frame.returns_reference)
        result = locate(*operand);
    else if (type.as_class() && !frame.result.is_null())
        result.known = initialize(frame.result, type, *operand);
    else if (type.is_void() || type.as_class())
        result = discard(*operand);
    else
        result = prvalue(*operand);
    if (!result || !end_full_expression(mark, *operand))
        return failed();
    return {.value = result.value, .jump = Jump::Return};
}

Evaluator::Flow Evaluator::execute(Statement s)
{
    /* (on the way to a case label: only the blocks and labels that may hold
       it are entered; a declaration passed over has an object with no
       value) */
    if (frame.seeking && s.kind() != StatementKind::Compound &&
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
        if (frame.seeking) {
            for (Statement inner : s.statements()) {
                Flow flow = execute(inner);
                if (flow.jump != Jump::None)
                    return flow;
            }
            return {};
        }
        return block(s);
    case StatementKind::Case:
        if (frame.seeking && *frame.seeking == s)
            frame.seeking = none_value;
        return execute(s.labeled());
    default:
        break;
    }
    if (++steps > step_limit) {
        (void)out_of_steps();
        return failed();
    }
    switch (s.kind()) {
    case StatementKind::Return:
        return returned(s);
    case StatementKind::Declaration:
        for (Variable variable : s.variables()) {
            Flow flow = declare(variable, s.where(), true);
            if (flow.jump != Jump::None)
                return flow;
        }
        return {};
    case StatementKind::Expression:
        if (auto operand = s.operand()) {
            uint32_t mark = memory.top();
            if (!discard(*operand) || !end_full_expression(mark, *operand))
                return failed();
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
    (void)unsupported(s.where(), "expr.const",
                      "the constant evaluation of this statement");
    return failed();
}

} // namespace cplusplus::sema2
