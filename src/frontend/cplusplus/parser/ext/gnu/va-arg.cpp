/*
 * va-arg.cpp: [ext:gnu_va_arg] (GCC manual 6.55, <cstdarg>'s va_arg
 * ([cstdarg.syn]): "The va_arg macro ... the expression has the type of
 * the second argument").  The builtin form is the primitive <stdarg.h>
 * expands va_arg to:
 *
 *     primary-expression:
 *         gnu-va-arg-expression
 *
 *     gnu-va-arg-expression:
 *         __builtin_va_arg ( assignment-expression , type-id )
 */
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

node_index parser::gnu_va_arg_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __builtin_va_arg */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after __builtin_va_arg", "ext.gnu");
    flag_set greater(greater_is_operator, true);
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::COMMA))
        return expected("',' after the va_list", "ext.gnu");
    type_id();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end __builtin_va_arg", "ext.gnu");
    return finish_node(syntax_kind::gnu_va_arg_expression, mark, first);
}

} // namespace cplusplus
