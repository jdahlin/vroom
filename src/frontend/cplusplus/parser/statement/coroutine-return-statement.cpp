/*
 * coroutine-return-statement.cpp: [stmt.return.coroutine] The co_return
 * statement.
 *
 *     coroutine-return-statement:
 *         co_return expr-or-braced-init-list_opt ;
 *
 * [stmt.jump]/1 makes it a jump-statement.  co_return is a keyword from
 * C++20 ([lex.key]).
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::coroutine_return_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* co_return */
    if (!at(PreprocessingOpOrPunc::Semicolon)) {
        /* expr-or-braced-init-list ([dcl.init]) */
        if (at(PreprocessingOpOrPunc::LeftBrace)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
        } else {
            expression();
        }
        if (failed())
            return 0;
    }
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the coroutine-return-statement",
                        "stmt.return.coroutine");
    return finish_node(SyntaxKind::CoroutineReturnStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
