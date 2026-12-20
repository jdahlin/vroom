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

/* [stmt.expr]/1: "The expression is a discarded-value expression"; "An
   expression statement with the expression missing is called a null
   statement." */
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
    /* [expr.context]/2: "If the (possibly converted) expression is a
       glvalue of volatile-qualified type and it is one of" an
       id-expression or an indirection (of the model's), "the
       lvalue-to-rvalue conversion is applied": the object is read (an
       array is not: [conv.lval]/1 takes a non-array type, and clang reads
       none) */
    Expression discarded = *value;
    if (!discarded.is_prvalue() && discarded.type().is_volatile() &&
        !discarded.type().as_array() &&
        (discarded.kind() == ExpressionKind::Name ||
         discarded.kind() == ExpressionKind::Indirection)) {
        if (discarded.type().as_class())
            return context.not_yet(operand, "expr.context",
                                   "a discarded volatile object of class "
                                   "type");
        discarded = context.lvalue_to_rvalue(discarded);
    }
    return context.expression_statement(at, discarded);
}

} // namespace cplusplus::sema2
