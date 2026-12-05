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
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

node_index parser::clang_convertvector_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __builtin_convertvector */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after __builtin_convertvector", "ext.clang");
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::COMMA))
        return expected("',' after the vector", "ext.clang");
    flag_set greater(greater_is_operator, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end __builtin_convertvector", "ext.clang");
    return finish_node(syntax_kind::clang_convertvector_expression, mark,
                       first);
}

} // namespace cplusplus
