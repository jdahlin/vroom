/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 *
 * [stmt.expr]/1: "An expression statement with the expression missing is
 * called a null statement."
 */
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::expression_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (!at(PreprocessingOpOrPunc::SEMICOLON)) {
        expression();
        if (failed())
            return 0;
    }
    if (!accept(PreprocessingOpOrPunc::SEMICOLON))
        return expected("';' after the expression", "stmt.expr");
    return finish_node(SyntaxKind::expression_statement, mark, first);
}

} // namespace cplusplus
