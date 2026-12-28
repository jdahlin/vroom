/*
 * asm-statement.cpp: [ext:gnu_asm_statements] (GCC manual 6.47, Using
 * Assembly Language with C): "The asm keyword allows you to embed
 * assembler instructions within C code."  Basic asm has a template alone,
 * extended asm gives the operands the template names:
 *
 *     statement:
 *         gnu-asm-statement
 *
 *     gnu-asm-statement:
 *         asm gnu-asm-qualifier-seq_opt ( string-literal ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt ) ;
 *         asm gnu-asm-qualifier-seq_opt ( string-literal : gnu-asm-operand-list_opt : gnu-asm-operand-list_opt : gnu-asm-clobber-list_opt : gnu-asm-label-list_opt ) ;
 *
 *     gnu-asm-qualifier-seq:
 *         gnu-asm-qualifier-seq_opt gnu-asm-qualifier
 *
 *     gnu-asm-qualifier:
 *         volatile
 *         inline
 *         goto
 *
 *     gnu-asm-operand-list:
 *         gnu-asm-operand
 *         gnu-asm-operand-list , gnu-asm-operand
 *
 *     gnu-asm-operand:
 *         string-literal ( expression )
 *         [ identifier ] string-literal ( expression )
 *
 *     gnu-asm-clobber-list:
 *         string-literal
 *         gnu-asm-clobber-list , string-literal
 *
 *     gnu-asm-label-list:
 *         identifier
 *         gnu-asm-label-list , identifier
 *
 * The tree is flat: the tokens of the statement, with a gnu-asm-operand
 * node for each operand; the sections are told apart by their ':' tokens
 * ("::" is two, an empty section between them).  The string literals are
 * ordinary ones: clang rejects a wide or unicode one ("cannot use wide
 * string literal in 'asm'").  A qualifier given twice is GCC's "duplicate
 * asm qualifier".  The label section is asm goto's, and asm goto has one
 * with a label in it (clang: "expected ':'", "expected identifier").
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* an ordinary string-literal, one token */
bool Parser::gnu_asm_string(const char *what)
{
    bool ordinary = peek().kind == TokenKind::Literal &&
                    peek().literal == LiteralKind::StringLiteral;
    size_t count = 0;
    const PreprocessingToken *piece = tokens.pieces(position, &count);
    for (size_t i = 0; ordinary && i < count; i++)
        ordinary = piece[i].prefix == EncodingPrefix::None;
    if (!ordinary) {
        expected(what, "ext.gnu");
        return false;
    }
    add_token();
    return true;
}

/* [ symbolic-name ] constraint ( expression ) */
NodeIndex Parser::gnu_asm_operand()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(PreprocessingOpOrPunc::LeftBracket)) {
        add_token();
        if (!at_identifier())
            return expected("a symbolic name for the asm operand", "ext.gnu");
        add_token();
        if (!accept(PreprocessingOpOrPunc::RightBracket))
            return expected("']' after the symbolic name", "ext.gnu");
    }
    if (!gnu_asm_string("an ordinary string-literal, the constraint"))
        return 0;
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after the constraint", "ext.gnu");
    {
        FlagSet greater(greater_is_operator, true);
        expression();
    }
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the asm operand", "ext.gnu");
    return finish_node(SyntaxKind::GnuAsmOperand, mark, first);
}

NodeIndex Parser::gnu_asm_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* asm */
    bool seen_volatile = false, seen_inline = false, seen_goto = false;
    for (;;) {
        Optional<bool &> seen;
        if (at(StandardKeyword::Volatile))
            seen = seen_volatile;
        else if (at(StandardKeyword::Inline))
            seen = seen_inline;
        else if (at(StandardKeyword::Goto))
            seen = seen_goto;
        if (!seen)
            break;
        if (*seen)
            return violates("an asm qualifier is given once", "ext.gnu",
                            position);
        *seen = true;
        add_token();
    }
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after asm", "ext.gnu");
    if (!gnu_asm_string("an ordinary string-literal, the assembler template"))
        return 0;
    /* the section each ':' begins: 1 outputs, 2 inputs, 3 clobbers, 4 labels */
    unsigned section = 0, labels = 0;
    for (;;) {
        unsigned colons = 0;
        if (at(PreprocessingOpOrPunc::Colon))
            colons = 1;
        else if (at(PreprocessingOpOrPunc::ColonColon))
            colons = 2;
        if (!colons)
            break;
        /* the labels are asm goto's alone */
        if (section + colons > 4 || (section + colons == 4 && !seen_goto))
            return expected("')' to end the asm statement", "ext.gnu");
        add_token();
        /* the section of the last ':'; "::" leaves the one before empty */
        section += colons;
        bool empty = at(PreprocessingOpOrPunc::RightParenthesis) ||
                     at(PreprocessingOpOrPunc::Colon) ||
                     at(PreprocessingOpOrPunc::ColonColon);
        if (empty)
            continue;
        do {
            if (section <= 2) {
                gnu_asm_operand();
                if (failed())
                    return 0;
            } else if (section == 3) {
                if (!gnu_asm_string("an ordinary string-literal, a clobber"))
                    return 0;
            } else {
                if (!at_identifier())
                    return expected("a label of the asm goto", "ext.gnu");
                add_token();
                labels++;
            }
        } while (accept(PreprocessingOpOrPunc::Comma));
    }
    /* asm goto names at least one label: clang's "expected ':'" and
       "expected identifier" */
    /* (a basic asm, no ':' at all, takes the qualifier too: clang) */
    if (seen_goto && section && section < 4)
        return expected("':' to begin the labels of the asm goto", "ext.gnu");
    if (seen_goto && section && !labels)
        return expected("a label of the asm goto", "ext.gnu");
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end the asm statement", "ext.gnu");
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the asm statement", "ext.gnu");
    return finish_node(SyntaxKind::GnuAsmStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
