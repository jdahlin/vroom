/*
 * asm-declaration.cpp: [dcl.asm] The asm declaration.
 *
 *     asm-declaration:
 *         attribute-specifier-seq_opt asm ( string-literal ) ;
 *
 * [dcl.asm]/1: "The asm declaration is conditionally-supported; its
 * meaning is implementation-defined."  GNU's asm with operands and an asm
 * label after a declarator are extensions (P9).
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

NodeIndex Parser::asm_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return nullptr;
    if (!accept(StandardKeyword::Asm))
        return expected("'asm'", "dcl.asm");
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after asm", "dcl.asm");
    if (peek().literal != LiteralKind::StringLiteral)
        return expected("a string-literal", "dcl.asm");
    add_token();
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' after the string-literal", "dcl.asm");
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the asm-declaration", "dcl.asm");
    return finish_node(SyntaxKind::AsmDeclaration, mark, first);
}

} // namespace cplusplus
