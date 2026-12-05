/*
 * offsetof.cpp: [ext:gnu_offsetof] (GCC manual 6.53, Support for
 * offsetof): the primitive <cstddef>'s offsetof expands to
 * ([support.types.layout]/1: "The macro offsetof(type, member-designator)
 * ... accepts a restricted set of type arguments"; libc++ applies it to
 * classes that are not standard-layout too, which GCC and clang allow).
 *
 *     primary-expression:
 *         gnu-offsetof-expression
 *
 *     gnu-offsetof-expression:
 *         __builtin_offsetof ( type-id , gnu-offsetof-member-designator )
 *
 *     gnu-offsetof-member-designator:
 *         identifier
 *         gnu-offsetof-member-designator . identifier
 *         gnu-offsetof-member-designator [ expression ]
 */
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

node_index parser::gnu_offsetof_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __builtin_offsetof */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after __builtin_offsetof", "ext.gnu");
    flag_set greater(greater_is_operator, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::COMMA))
        return expected("',' after the type-id", "ext.gnu");
    if (!at_identifier())
        return expected("a member's name", "ext.gnu");
    add_token();
    for (;;) {
        if (accept(preprocessing_op_or_punc::DOT)) {
            if (!at_identifier())
                return expected("a member's name after '.'", "ext.gnu");
            add_token();
        } else if (accept(preprocessing_op_or_punc::LEFT_BRACKET)) {
            expression();
            if (failed())
                return 0;
            if (!accept(preprocessing_op_or_punc::RIGHT_BRACKET))
                return expected("']' to end the subscript", "ext.gnu");
        } else {
            break;
        }
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end __builtin_offsetof", "ext.gnu");
    return finish_node(syntax_kind::gnu_offsetof_expression, mark, first);
}

} // namespace cplusplus
