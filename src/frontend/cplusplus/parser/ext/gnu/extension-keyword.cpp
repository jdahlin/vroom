/*
 * extension-keyword.cpp: [ext:gnu_extension_keyword] (GCC manual 6.48,
 * Alternate Keywords): "-pedantic and other options cause warnings for many
 * GNU C extensions.  You can prevent such warnings within one expression by
 * writing __extension__ before the expression."  GCC and clang take it
 * before a declaration as well, at namespace, class and block scope:
 *
 *     declaration:
 *         __extension__ declaration
 *
 *     member-declaration:
 *         __extension__ member-declaration
 *
 *     block-declaration:
 *         __extension__ block-declaration
 *
 *     unary-expression:
 *         __extension__ cast-expression
 *
 * The keyword changes no meaning: only which diagnostics are issued.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::gnu_extension_prefixed(NodeIndex (Parser::*alternative)())
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __extension__ */
    (this->*alternative)();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::GnuExtensionDeclaration, mark, first);
}

NodeIndex Parser::ignored_specifier_prefixed()
{
    return gnu_extension_prefixed(&Parser::declaration_alternative);
}

NodeIndex Parser::gnu_extension_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __extension__ */
    cast_expression();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::GnuExtensionExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
