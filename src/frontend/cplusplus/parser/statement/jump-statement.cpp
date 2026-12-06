/*
 * jump-statement.cpp: [stmt.jump] Jump statements, with [stmt.break],
 * [stmt.cont], [stmt.return] and [stmt.goto].
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * coroutine-return-statement is coroutine-return-statement.cpp's.
 */
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::jump_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    StandardKeyword k = keyword_of(peek());
    add_token();
    if (k == StandardKeyword::return_ &&
        !at(PreprocessingOpOrPunc::SEMICOLON)) {
        /* expr-or-braced-init-list ([dcl.init]) */
        if (at(PreprocessingOpOrPunc::LEFT_BRACE)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
        } else {
            expression();
        }
        if (failed())
            return 0;
    } else if (k == StandardKeyword::goto_) {
        if (at(PreprocessingOpOrPunc::STAR)) {
            /* [ext:gnu_labels_as_values] */
            if (tokens.files.behavior.has(Extension::gnu_labels_as_values))
                return gnu_computed_goto(mark, first);
            return beyond_this_step();
        }
        if (!at_identifier())
            return expected("an identifier after goto", "stmt.goto");
        add_token();
    }
    if (!accept(PreprocessingOpOrPunc::SEMICOLON))
        return expected("';' after the jump-statement", "stmt.jump");
    return finish_node(SyntaxKind::jump_statement, mark, first);
}

} // namespace cplusplus
