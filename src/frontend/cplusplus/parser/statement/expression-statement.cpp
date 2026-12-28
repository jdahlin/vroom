/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 *
 * [stmt.expr]/1: "An expression statement with the expression missing is
 * called a null statement."
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::expression_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (!at(PreprocessingOpOrPunc::Semicolon)) {
        expression();
        if (failed())
            return 0;
    }
    /* (Parser::statement reported that it is missing) */
    if (without_semicolon == position && position > first)
        return finish_node(SyntaxKind::ExpressionStatement, mark, first);
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the expression", "stmt.expr");
    return finish_node(SyntaxKind::ExpressionStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
