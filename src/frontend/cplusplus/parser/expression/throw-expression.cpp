/*
 * throw-expression.cpp: [expr.throw] Throwing an exception.
 *
 *     throw-expression:
 *         throw assignment-expression_opt
 *
 * [expr.ass]/1 makes it one of the assignment-expressions.  The operand is
 * absent when what follows cannot begin an assignment-expression: the end
 * of the enclosing expression, statement or initializer ([expr.throw]/4: "A
 * throw-expression with no operand rethrows the currently handled
 * exception").
 */
#include <array>
#include "../../cplusplus-internal.h"

namespace cplusplus
{
namespace
{

/* the tokens after which nothing of an assignment-expression follows */
bool ends_operand(parser &p)
{
    static const auto ends = std::to_array<const preprocessing_op_or_punc>(
        {preprocessing_op_or_punc::SEMICOLON,
         preprocessing_op_or_punc::RIGHT_PARENTHESIS,
         preprocessing_op_or_punc::RIGHT_BRACKET,
         preprocessing_op_or_punc::RIGHT_BRACE, preprocessing_op_or_punc::COMMA,
         preprocessing_op_or_punc::COLON, preprocessing_op_or_punc::ELLIPSIS});
    if (p.at_end())
        return true;
    for (preprocessing_op_or_punc op : ends)
        if (p.at(op))
            return true;
    return false;
}
} // namespace

node_index parser::throw_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* throw */
    if (!ends_operand(*this)) {
        assignment_expression();
        if (failed())
            return 0;
    }
    return finish_node(syntax_kind::throw_expression, mark, first);
}

} // namespace cplusplus
