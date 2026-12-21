/*
 * selection-statement.cpp: [stmt.select] Selection statements.
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 */
#include "statements.h"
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
        return context.not_yet(written, "stmt.switch", "a switch statement");
    if (parts.qualifier)
        return context.not_yet(parts.qualifier, "stmt.if",
                               "if constexpr or if consteval");
    if (parts.condition.is(SyntaxKind::Condition))
        return context.not_yet(parts.condition, "stmt.pre",
                               "a condition that declares a variable");
    BlockScope block(context);
    Optional<Statement> init;
    if (parts.init) {
        auto analysed = statement(syntax::Statement(parts.init));
        if (!analysed)
            return analysed.failure();
        init = *analysed;
    }
    /* [stmt.pre]/6: "The value of a condition that is an expression is the
       value of the expression, contextually converted to bool for
       statements other than switch; if that conversion is ill-formed, the
       program is ill-formed." */
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto condition = expressions.expression(parts.condition);
    if (!condition)
        return condition.failure();
    auto converted =
        expressions.contextually_converted(parts.condition, *condition);
    if (!converted)
        return converted.failure();
    if (!*converted)
        return expressions.not_contextually_bool(parts.condition, *condition);
    if (context.binary_count() != binaries)
        InitializationRules(context).check_full_expression(**converted);
    auto then = substatement(parts.then);
    if (!then)
        return then.failure();
    Optional<Statement> otherwise;
    if (parts.otherwise) {
        auto analysed = substatement(parts.otherwise);
        if (!analysed)
            return analysed.failure();
        otherwise = *analysed;
    }
    return context.if_statement(context.location(written), init, **converted,
                                *then, otherwise);
}

} // namespace cplusplus::sema2
