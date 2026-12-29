/*
 * delete-expression.cpp: [expr.delete] Delete.
 *
 *     delete-expression:
 *         ::_opt delete cast-expression
 *         ::_opt delete [ ] cast-expression
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [expr.delete]/1: "Whenever the delete keyword is immediately followed by
 * empty square brackets, it shall be interpreted as the second
 * alternative."  A '[' with anything in it begins the operand (a
 * lambda-expression).
 */
NodeIndex Parser::delete_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    accept(PreprocessingOpOrPunc::ColonColon);
    add_token(); /* delete */
    if (at(PreprocessingOpOrPunc::LeftBracket) &&
        at(PreprocessingOpOrPunc::RightBracket, 1)) {
        add_token();
        add_token();
    }
    cast_expression();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::DeleteExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
