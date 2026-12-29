/*
 * uuidof.cpp: [ext:microsoft_uuidof] (clang's ParseCXXUuidof): __uuidof, the
 * GUID that __declspec(uuid("...")) gives a class (COM's interfaces).
 *
 *     primary-expression:
 *         microsoft-uuidof-expression
 *
 *     microsoft-uuidof-expression:
 *         __uuidof ( type-id )
 *         __uuidof ( expression )
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::microsoft_uuidof_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __uuidof */
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __uuidof", "ext.microsoft");
    /* (what can be a type-id is one, as typeid's: [dcl.ambig.res]/2) */
    if (!parenthesized_type_id(false)) {
        if (failed())
            return 0;
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' after the operand of __uuidof",
                            "ext.microsoft");
    }
    return finish_node(SyntaxKind::MicrosoftUuidofExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
