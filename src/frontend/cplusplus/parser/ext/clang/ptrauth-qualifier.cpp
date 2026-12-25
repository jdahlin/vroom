/*
 * ptrauth-qualifier.cpp: [ext:clang_ptrauth_qualifier] (clang Pointer
 * Authentication, __ptrauth qualifier): how a pointer is signed in memory.
 *
 *     decl-specifier:
 *         clang-ptrauth-qualifier
 *
 *     ptr-operator:
 *         * attribute-specifier-seq_opt cv-qualifier-seq_opt
 *             clang-ptrauth-qualifier cv-qualifier-seq_opt
 *
 *     clang-ptrauth-qualifier:
 *         __ptrauth ( expression-list )
 *
 * The number of the expressions, 1 to 3, is analysis's to check.
 */
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

/* (sema2's: the default analysis has no such type) */
bool Parser::at_ptrauth_qualifier()
{
    return tokens.files.behavior.sema2 && at(ExtensionKeyword::Ptrauth);
}

NodeIndex Parser::clang_ptrauth_qualifier()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __ptrauth */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after __ptrauth", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    do {
        assignment_expression();
        if (failed())
            return 0;
    } while (accept(PreprocessingOpOrPunc::Comma));
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the __ptrauth qualifier", "ext.clang");
    return finish_node(SyntaxKind::ClangPtrauthQualifier, mark, first);
}

} // namespace cplusplus
