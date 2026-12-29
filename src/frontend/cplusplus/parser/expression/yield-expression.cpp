/*
 * yield-expression.cpp: [expr.yield] Yielding.
 *
 *     yield-expression:
 *         co_yield assignment-expression
 *         co_yield braced-init-list
 *
 * [expr.ass]/1 makes it one of the assignment-expressions.  Where it may
 * appear ([expr.yield]/1: "A yield-expression shall appear only within a
 * suspension context of a function") is a semantic rule.  co_yield is a
 * keyword from C++20 ([lex.key]), so nothing else checks the edition.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::yield_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* co_yield */
    if (at(PreprocessingOpOrPunc::LeftBrace)) {
        if (list_initialization_missing())
            return 0;
        braced_init_list();
    } else {
        assignment_expression();
    }
    if (failed())
        return 0;
    return finish_node(SyntaxKind::YieldExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
