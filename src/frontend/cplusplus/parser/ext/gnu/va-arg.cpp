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
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::gnu_va_arg_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __builtin_va_arg */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __builtin_va_arg", "ext.gnu");
    FlagSet greater(greater_is_operator, true);
    assignment_expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Comma))
        return expected("',' after the va_list", "ext.gnu");
    FlagSet only(type_id_only, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end __builtin_va_arg", "ext.gnu");
    return finish_node(SyntaxKind::GnuVaArgExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
