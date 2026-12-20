/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 */
#include "statements.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
{

/* [stmt.expr]/1: "The expression is a discarded-value expression"
   ([expr.context]/2: no lvalue-to-rvalue conversion of a non-volatile
   glvalue); "An expression statement with the expression missing is
   called a null statement." */
Analysed<Statement>
StatementRules::expression_statement(ExpressionStatement written)
{
    Location at = context.location(written);
    SyntaxElement operand = syntax::expression_statement_operand(written);
    if (!operand)
        return context.expression_statement(at, none_value);
    ExpressionRules expressions(context);
    auto value = expressions.expression(operand);
    if (!value)
        return value.failure();
    return context.expression_statement(at, *value);
}

} // namespace cplusplus::sema2
