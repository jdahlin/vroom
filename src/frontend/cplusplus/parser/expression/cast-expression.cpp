/*
 * cast-expression.cpp: [expr.cast] Explicit type conversion (cast notation).
 *
 *     cast-expression:
 *         unary-expression
 *         ( type-id ) cast-expression
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [expr.cast]/1: "The result of the expression (T) cast-expression is of
 * type T."  Whether a '(' begins the second alternative or a
 * unary-expression (a parenthesized expression, [expr.prim.paren]) is
 * [dcl.ambig.res]/2's rule, ambiguity-resolution.cpp.  The first alternative
 * passes its unary-expression on.
 */
NodeIndex Parser::cast_expression()
{
    /* as for assignment-expression: here for the casts and unary
       operators, which nest without one */
    NestingLevel level(*this);
    if (!nesting_within_limit("an expression nested no deeper than this "
                              "implementation's limit"))
        return 0;
    if (at_plain_operand())
        return plain_operand();
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return unary_expression();
    size_t mark = begin_node();
    TokenIndex first = position;
    if (!parenthesized_type_id(true)) {
        if (failed())
            return 0;
        return unary_expression();
    }
    /* (parenthesized_type_id leaves a '{' only for
       [ext:gnu_compound_literals]) */
    if (at(PreprocessingOpOrPunc::LeftBrace))
        return gnu_compound_literal(mark, first);
    cast_expression();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::CastExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
