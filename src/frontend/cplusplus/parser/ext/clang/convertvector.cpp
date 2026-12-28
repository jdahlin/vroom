/*
 * convertvector.cpp: [ext:clang_convertvector] (clang Language Extensions,
 * Vector Operations, __builtin_convertvector): each element of a vector
 * converted to the element type of a vector type of as many elements, as
 * a C cast of each would.  libc++'s <__algorithm/simd_utils.h> converts a
 * comparison's mask to a vector of bool with it.
 *
 *     primary-expression:
 *         clang-convertvector-expression
 *
 *     clang-convertvector-expression:
 *         __builtin_convertvector ( assignment-expression , type-id )
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::clang_convertvector_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __builtin_convertvector */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __builtin_convertvector", "ext.clang");
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Comma))
        return expected("',' after the vector", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    FlagSet only(type_id_only, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end __builtin_convertvector", "ext.clang");
    return finish_node(SyntaxKind::ClangConvertvectorExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
