/*
 * asm-label.cpp: [ext:gnu_asm_labels] (GCC manual 6.47.4, Controlling
 * Names Used in Assembler Code): "You can specify the name to be used in
 * the assembler code for a C function or variable by writing the asm (or
 * __asm__) keyword after the declarator."  GCC's attribute-specifiers may
 * follow it ("immediately before the comma, = or semicolon terminating the
 * declaration"):
 *
 *     declarator:
 *         ptr-declarator gnu-asm-label gnu-attribute-specifier-seq_opt
 *         noptr-declarator parameters-and-qualifiers trailing-return-type gnu-asm-label gnu-attribute-specifier-seq_opt
 *
 *     gnu-asm-label:
 *         asm ( string-literal )
 *
 * Only after a declarator that has a declarator-id: an abstract-declarator
 * names nothing to give an assembler name to.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

bool Parser::gnu_declarator_suffix_follows(const DeclaratorFacts &facts)
{
    if (!facts.has_id)
        return false;
    if (at(StandardKeyword::Asm) &&
        at(PreprocessingOpOrPunc::LeftParenthesis, 1) &&
        has(Extension::GnuAsmLabels))
        return true;
    return at_gnu_attribute();
}

NodeIndex Parser::gnu_declarator_suffix(size_t mark, TokenIndex first,
                                        DeclaratorFacts &facts)
{
    if (at(StandardKeyword::Asm) && has(Extension::GnuAsmLabels)) {
        size_t label_mark = begin_node();
        TokenIndex label_first = position;
        add_token();
        if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after asm", "ext.gnu");
        /* clang: "cannot use wide string literal in 'asm'", nor a unicode
           one, nor one with a ud-suffix */
        bool ordinary = peek().kind == TokenKind::Literal &&
                        peek().literal == LiteralKind::StringLiteral;
        size_t count = 0;
        const PreprocessingToken *piece = tokens.pieces(position, &count);
        for (size_t i = 0; ordinary && i < count; i++)
            ordinary = piece[i].prefix == EncodingPrefix::None;
        if (!ordinary)
            return expected("an ordinary string-literal, the assembler name",
                            "ext.gnu");
        add_token();
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' to end the asm label", "ext.gnu");
        finish_node(SyntaxKind::GnuAsmLabel, label_mark, label_first);
    }
    gnu_attributes_opt();
    if (failed())
        return 0;
    facts.node = finish_node(SyntaxKind::GnuDeclarator, mark, first);
    return facts.node;
}

} // namespace cplusplus

} // extern "C++"
