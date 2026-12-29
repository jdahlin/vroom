/*
 * statement.cpp: the execution of a constexpr function's statements
 * (evaluator.h).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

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

/* [stmt.block]: a block, whose objects end with it */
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
    /* /1: "If the first substatement is reached via a label, the condition
       is not evaluated and the second substatement is not executed." */
    if (frame.seeking) {
        /* (a jump past them: the variables are there, uninitialized) */
        if (auto init = s.init_statement(); init)
            flow = execute(*init);
        flow = execute(s.then_statement());
        if (frame.seeking)
            if (auto second = s.else_statement())
                flow = execute(*second);
        return leave(mark, flow);
    }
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

/* [stmt.while], [stmt.do], [stmt.for]; one whose body holds the case label
   sought begins there */
Evaluator::Flow Evaluator::iteration(Statement s)
{
    uint32_t mark = memory.top();
    Flow flow;
    bool test = s.kind() != StatementKind::Do;
    if (frame.seeking) {
        if (!holds_label(s.body()))
            return {};
        test = false;
    }
    if (auto init = s.init_statement())
        flow = execute(*init);
    auto declaration = s.condition_declaration();
    auto condition = s.loop_condition();
    auto increment = s.increment();
    Statement body = s.body();
    while (flow.jump == Jump::None) {
        /* (each iteration is a step, of an empty body too) */
        if (++steps > step_limit) {
            (void)out_of_steps();
            failure.place = body.where();
            flow = failed();
            break;
        }
        /* [stmt.while]/2: "The variable created in the condition is
           destroyed and created with each iteration of the loop." */
        uint32_t iteration = memory.top();
        if (test && declaration) {
            flow = execute(*declaration);
            if (flow.jump != Jump::None)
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
        /* (the label is not in it) */
        if (frame.seeking)
            break;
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
        flow = leave(iteration, flow);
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
            FundamentalType type = s.loop_condition()->type().representation();
            CaseMatch match{.context = context,
                            .type = type,
                            .known =
                                held(condition, s.loop_condition()->type()),
                            .matched = none_value,
                            .fallback = none_value};
            each_case(s.body(), match);
            Optional<Statement> matched = match.target();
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
    /* [dcl.struct.bind]/1: a structured binding is a name of what it is bound
       to, no object of its own */
    if (variable.binding())
        return {};
    Type type = variable.type();
    if (variable.storage_duration() != StorageDuration::Automatic) {
        /* [expr.const]/5: a variable of static storage duration that is
           usable in constant expressions is one without its declaration's
           execution ([ext:clang_later_edition_features]: not before C++23);
           clang: control may not flow through another's definition */
        if (variable.is_constexpr())
            return {};
        if (auto init = variable.initializer();
            init && variable.is_potentially_constant()) {
            if (variable_value(*init, variable))
                return {};
            if (failure.status == EvaluationStatus::Unsupported)
                return failed();
        }
        const char *note = "control flows through the definition of a static "
                           "variable";
        if (variable.is_thread_local())
            note = "control flows through the definition of a thread_local "
                   "variable";
        failure = {.status = EvaluationStatus::NotConstant,
                   .violation = Violation::Stated,
                   .place = variable.where(),
                   .what = note};
        return failed();
    }
    /* (no clang rule to follow: its call at the scope's end) */
    if (variable.symbol_attributes().cleanup) {
        (void)unsupported(at, "expr.const",
                          "a cleanup attribute in a constant evaluation");
        return failed();
    }
    auto init = variable.initializer();
    /* [dcl.struct.bind]/1: the array copied, until the copy is made */
    Optional<TemporaryRange> array = copied_array;
    copied_array = none_value;
    Evaluated made = make(at, type, variable.index());
    if (!made)
        return failed();
    uint32_t mark = memory.top();
    if (!initialized)
        return {};
    bool made_whole = true;
    if (init)
        made_whole = initialize(made.address(), type, *init,
                                !variable.is_copied_array());
    /* [dcl.init]/12: default-initialized */
    else if (frame.call)
        made_whole = default_initialize(made.address(), type, *frame.call);
    if (!made_whole) {
        if (!overlooked())
            return failed();
        memory.truncate(mark);
        return {};
    }
    if (variable.keeps_temporaries())
        for (uint32_t i = mark; i < memory.top(); i++)
            memory[i].extended = memory[i].extended || memory[i].temporary;
    if (init && variable.is_copied_array())
        copied_array = TemporaryRange{.first = mark, .end = memory.top()};
    else if (init && !end_full_expression(mark, *init))
        return failed();
    if (init && array && !end_temporaries(*array, *init))
        return failed();
    destroyed_later(made.address(), type);
    seal(made.address(), type);
    return {};
}

/* [stmt.return] */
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
    else if ((type.as_class() || type.as_vector() || type.as_complex()) &&
             !frame.result.is_null())
        result.known = initialize(frame.result, type, *operand);
    else if (type.is_void() || type.as_class())
        result = discard(*operand);
    else
        result = prvalue(*operand);
    if (!result || !end_full_expression(mark, *operand))
        return failed();
    return {.value = result.constant(), .jump = Jump::Return};
}

/* [stmt.stmt] */
Evaluator::Flow Evaluator::execute(Statement s)
{
    /* (on the way to a case label the statements that may hold it are
       entered; a declaration passed over has an object with no value) */
    switch (s.kind()) {
    case StatementKind::Compound:
        return block(s);
    case StatementKind::Case:
        if (frame.seeking && *frame.seeking == s)
            frame.seeking = none_value;
        return execute(s.labeled());
    case StatementKind::Label:
    case StatementKind::LocalLabel:
        return execute(s.labeled());
    default:
        break;
    }
    if (frame.seeking)
        switch (s.kind()) {
        case StatementKind::If:
            return selection(s);
        case StatementKind::While:
        case StatementKind::Do:
        case StatementKind::For:
            return iteration(s);
        case StatementKind::Declaration:
            for (Variable variable : s.variables()) {
                Flow flow = declare(variable, s.where(), false);
                if (flow.jump != Jump::None)
                    return flow;
            }
            return {};
        default:
            return {};
        }
    if (++steps > step_limit) {
        (void)out_of_steps();
        failure.place = s.where();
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
            if (!discard(*operand) || !end_full_expression(mark, *operand)) {
                if (!overlooked())
                    return failed();
                memory.truncate(mark);
            }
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
    /* C++23's assume attribute: an assumption that would be false is
       undefined behavior; one that has no value here is no constant
       expression either ([impl.clang]) */
    case StatementKind::Assume: {
        uint32_t mark = memory.top();
        Evaluated assumed = full(*s.operand());
        if (!assumed)
            return failed();
        if (!assumed.value) {
            (void)stated(*s.operand(), "assumption evaluated to false");
            return failed();
        }
        return leave(mark, {});
    }
    /* [dcl.attr.fallthrough]: a null statement; [dcl.pre]/6: it declares
       nothing */
    case StatementKind::Fallthrough:
    case StatementKind::StaticAssert:
        return {};
    /* ([ext:clang_later_edition_features]) a goto statement is no part of a
       constant expression */
    case StatementKind::Goto:
    /* ([dcl.constexpr]/3.3: nor is an asm-definition) */
    case StatementKind::Assembly:
    case StatementKind::ComputedGoto:
        if (frame.call)
            (void)stated(*frame.call,
                         "subexpression not valid in a constant expression");
        else
            (void)unsupported(s.where(), "expr.const",
                              "a goto in a constant evaluation");
        return failed();
    default:
        break;
    }
    (void)unsupported(s.where(), "expr.const",
                      "the constant evaluation of this statement");
    return failed();
}

/* [impl.clang] */
Evaluated Evaluator::statement_expression(Expression e, ConstantAddress into)
{
    uint32_t mark = memory.top();
    Flow flow;
    Optional<Statement> last;
    for (Statement s : e.body().statements()) {
        if (last)
            flow = execute(*last);
        if (flow.jump != Jump::None)
            break;
        last = s;
    }
    Evaluated result = value(0);
    if (flow.jump == Jump::None && last) {
        if (e.type().is_void() && last->kind() != StatementKind::Expression)
            return stated(e, "this use of statement expressions is not "
                             "supported in a constant expression");
        if (e.type().is_void())
            flow = execute(*last);
        else if (e.type().as_class() || e.type().as_vector() ||
                 e.type().as_complex()) {
            if (!initialize(into, e.type(), *last->operand()))
                flow = failed();
        } else {
            result = prvalue(*last->operand());
            if (!result)
                flow = failed();
        }
    }
    flow = leave(mark, flow);
    if (flow.jump == Jump::Failed)
        return {};
    if (flow.jump != Jump::None)
        return stated(e, "this use of statement expressions is not supported "
                         "in a constant expression");
    return result;
}

} // namespace cplusplus::sema2

} // extern "C++"
