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
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::gnu_offsetof_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __builtin_offsetof */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __builtin_offsetof", "ext.gnu");
    FlagSet greater(greater_is_operator, true);
    FlagSet only(type_id_only, true);
    type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Comma))
        return expected("',' after the type-id", "ext.gnu");
    if (!at_identifier())
        return expected("a member's name", "ext.gnu");
    add_token();
    for (;;) {
        if (accept(PreprocessingOpOrPunc::Dot)) {
            if (!at_identifier())
                return expected("a member's name after '.'", "ext.gnu");
            add_token();
        } else if (accept(PreprocessingOpOrPunc::LeftBracket)) {
            expression();
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RightBracket))
                return expected("']' to end the subscript", "ext.gnu");
        } else {
            break;
        }
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end __builtin_offsetof", "ext.gnu");
    return finish_node(SyntaxKind::GnuOffsetofExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
