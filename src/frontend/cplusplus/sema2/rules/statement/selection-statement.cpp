/*
 * selection-statement.cpp: [stmt.select] Selection statements.
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 */
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../../context/restore.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [stmt.select]/2: "The substatement in a selection-statement (each
   substatement, in the else form of the if statement) implicitly defines
   a block scope" */
Analysed<Statement> StatementRules::substatement(SyntaxElement written)
{
    BlockScope block(context);
    Context::Nesting inner = context.nesting;
    inner.controlled = context.scope();
    Restore<Context::Nesting> nesting(context.nesting, inner);
    return statement(syntax::Statement(written));
}

/* [stmt.if]/1: "If the condition ([stmt.select]) yields true the first
   substatement is executed.  If the else part of the selection statement
   is present and the condition yields false, the second substatement is
   executed."  /3: the init-statement's names are in scope to the end of
   the statement, as if it were a block */
Analysed<Statement>
StatementRules::selection_statement(SelectionStatement written)
{
    syntax::SelectionParts parts = syntax::selection_parts(written);
    if (parts.is_switch)
        return switch_statement(written, parts);
    if (parts.qualifier && !parts.qualifier.is(StandardKeyword::Constexpr))
        return context.not_yet(parts.qualifier, "stmt.if", "if consteval");
    BlockScope block(context);
    Optional<Statement> init;
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (!analysed)
            return analysed.failure();
        init = *analysed;
    }
    Restore<bool> constant(context.constant_condition,
                           static_cast<bool>(parts.qualifier));
    auto condition = bool_condition(parts.condition);
    if (!condition)
        return condition.failure();
    /* (a case label in a substatement is not analysed yet) */
    Context::Nesting inner = context.nesting;
    inner.case_here = false;
    context.constant_condition = false;
    Restore<Context::Nesting> nesting(context.nesting, inner);
    /* [stmt.if]/2: which substatement is discarded, known before either is
       analysed */
    Optional<bool> chosen;
    if (parts.qualifier && !condition->is_value_dependent()) {
        auto held = constexpr_if_value(*condition);
        if (!held)
            return held.failure();
        chosen = *held;
    }
    bool discarded = context.nesting.discarded;
    context.nesting.discarded = discarded || (chosen && !*chosen);
    auto then = substatement(parts.then);
    if (!then)
        return then.failure();
    Optional<Statement> otherwise;
    if (parts.otherwise) {
        context.nesting.discarded = discarded || (chosen && *chosen);
        auto analysed = substatement(parts.otherwise);
        if (!analysed)
            return analysed.failure();
        otherwise = *analysed;
    }
    Location at = context.location(written);
    if (!parts.qualifier)
        return new (context) IfNode(at, init, *condition, *then, otherwise);
    /* [stmt.if]/2: "the value of the converted condition is ... the other
       substatement ... is a discarded statement" */
    if (!chosen)
        return new (context)
            IfNode(at, init, *condition, *then, otherwise, true);
    Optional<Statement> taken = otherwise;
    if (*chosen)
        taken = *then;
    return constexpr_if_taken(at, init, taken);
}

Analysed<bool> StatementRules::constexpr_if_value(Expression condition)
{
    InitializationRules initialization(context);
    auto value = initialization.constant_value(condition);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            condition.where(), "stmt.if",
            "constexpr if condition is not a constant expression");
        initialization.explain_not_constant(condition, condition.type());
        return failed;
    }
    return **value != 0;
}

/* the statement a constexpr if of this value is: its init-statement and
   the substatement not discarded */
Statement StatementRules::constexpr_if_taken(Location at,
                                             Optional<Statement> init,
                                             Optional<Statement> taken)
{
    if (!taken)
        taken =
            Statement(new (context) ExpressionStatementNode(at, none_value));
    if (!init)
        return *taken;
    ScratchFrame<Statement> both(context.scratch);
    both.append(*init);
    both.append(*taken);
    return new (context) CompoundNode(at, both);
}

} // namespace cplusplus::sema2
