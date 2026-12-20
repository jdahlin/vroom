/*
 * expressions.h: the rules of [expr] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class ExpressionRules
{
  public:
    explicit ExpressionRules(Context &context) : context(context)
    {
    }
    /* [expr.pre]: an expression as written (a node, or a token that stands
       for a primary-expression) */
    Analysed<Expression> expression(SyntaxElement written);

  private:
    /* [expr.prim]: a primary-expression that is one token */
    Analysed<Expression> primary_token(SyntaxElement token);
    /* [expr.prim.id.unqual] */
    Analysed<Expression> id_expression(SyntaxElement identifier);
    Analysed<Expression> unary_operation(UnaryOperation written);
    /* [expr.post] */
    Analysed<Expression> postfix_operation(PostfixOperation written);
    /* [expr.call] */
    Analysed<Expression> function_call(PostfixOperationCall written);
    /* [expr.prim.literal] */
    Analysed<Expression> literal(SyntaxElement token);
    /* [lex.icon] */
    Analysed<Expression> integer_literal(SyntaxElement token);

    Context &context;
};

} // namespace cplusplus::sema2
