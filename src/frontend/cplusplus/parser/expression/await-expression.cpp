/*
 * await-expression.cpp: [expr.await] Await.
 *
 *     await-expression:
 *         co_await cast-expression
 *
 * [expr.unary]/1 makes it one of the unary-expressions.  [expr.await]/2:
 * "An await-expression shall appear only in a potentially-evaluated
 * expression within the compound-statement of a function-body outside of a
 * handler": a semantic rule.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::await_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* co_await */
    cast_expression();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::AwaitExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
