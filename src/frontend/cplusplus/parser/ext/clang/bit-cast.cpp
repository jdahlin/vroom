/*
 * bit-cast.cpp: [ext:clang_bit_cast] (clang Language Extensions,
 * __builtin_bit_cast): the primitive libc++'s std::bit_cast is.  [bit.cast]/1:
 * "Returns: An object of type To.  Implicitly creates objects nested within
 * the result.  Each bit of the value representation of the result is equal
 * to the corresponding bit in the object representation of from."
 *
 *     primary-expression:
 *         clang-bit-cast-expression
 *
 *     clang-bit-cast-expression:
 *         __builtin_bit_cast ( type-id , assignment-expression )
 */
module;

#include <math.h>
#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_bit_cast_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __builtin_bit_cast */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __builtin_bit_cast", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Comma))
        return expected("',' after the type-id", "ext.clang");
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end __builtin_bit_cast", "ext.clang");
    return finish_node(SyntaxKind::ClangBitCastExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
