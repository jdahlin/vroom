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
module;

#include <array>
#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{
namespace
{

/* the tokens after which nothing of an assignment-expression follows */
bool ends_operand(Parser &p)
{
    static const auto ends = std::to_array<const PreprocessingOpOrPunc>(
        {PreprocessingOpOrPunc::Semicolon,
         PreprocessingOpOrPunc::RightParenthesis,
         PreprocessingOpOrPunc::RightBracket, PreprocessingOpOrPunc::RightBrace,
         PreprocessingOpOrPunc::Comma, PreprocessingOpOrPunc::Colon,
         PreprocessingOpOrPunc::Ellipsis});
    if (p.at_end())
        return true;
    for (PreprocessingOpOrPunc op : ends)
        if (p.at(op))
            return true;
    return false;
}
} // namespace

NodeIndex Parser::throw_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* throw */
    if (!ends_operand(*this)) {
        assignment_expression();
        if (failed())
            return 0;
    }
    return finish_node(SyntaxKind::ThrowExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
