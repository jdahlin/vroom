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
#include "../../../cplusplus-internal.h"

namespace cplusplus
{

/* an ordinary string-literal, one token */
bool parser::gnu_asm_string(const char *what)
{
    bool ordinary = peek().kind == token_kind::literal &&
                    peek().literal == literal_kind::string_literal;
    size_t count = 0;
    const preprocessing_token *piece = tokens.pieces(position, &count);
    for (size_t i = 0; ordinary && i < count; i++)
        ordinary = piece[i].prefix == encoding_prefix::none;
    if (!ordinary) {
        expected(what, "ext.gnu");
        return false;
    }
    add_token();
    return true;
}

/* [ symbolic-name ] constraint ( expression ) */
node_index parser::gnu_asm_operand()
{
    size_t mark = begin_node();
    token_index first = position;
    if (at(preprocessing_op_or_punc::LEFT_BRACKET)) {
        add_token();
        if (!at_identifier())
            return expected("a symbolic name for the asm operand", "ext.gnu");
        add_token();
        if (!accept(preprocessing_op_or_punc::RIGHT_BRACKET))
            return expected("']' after the symbolic name", "ext.gnu");
    }
    if (!gnu_asm_string("an ordinary string-literal, the constraint"))
        return 0;
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after the constraint", "ext.gnu");
    {
        flag_set greater(greater_is_operator, true);
        expression();
    }
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end the asm operand", "ext.gnu");
    return finish_node(syntax_kind::gnu_asm_operand, mark, first);
}

node_index parser::gnu_asm_statement()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* asm */
    bool seen_volatile = false, seen_inline = false, seen_goto = false;
    for (;;) {
        bool *seen = nullptr;
        if (at(standard_keyword::volatile_))
            seen = &seen_volatile;
        else if (at(standard_keyword::inline_))
            seen = &seen_inline;
        else if (at(standard_keyword::goto_))
            seen = &seen_goto;
        if (!seen)
            break;
        if (*seen)
            return violates("an asm qualifier is given once", "ext.gnu",
                            position);
        *seen = true;
        add_token();
    }
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after asm", "ext.gnu");
    if (!gnu_asm_string("an ordinary string-literal, the assembler template"))
        return 0;
    /* the section each ':' begins: 1 outputs, 2 inputs, 3 clobbers, 4 labels */
    unsigned section = 0, labels = 0;
    for (;;) {
        unsigned colons = 0;
        if (at(preprocessing_op_or_punc::COLON))
            colons = 1;
        else if (at(preprocessing_op_or_punc::COLON_COLON))
            colons = 2;
        if (!colons)
            break;
        /* the labels are asm goto's alone */
        if (section + colons > 4 || (section + colons == 4 && !seen_goto))
            return expected("')' to end the asm statement", "ext.gnu");
        add_token();
        /* the section of the last ':'; "::" leaves the one before empty */
        section += colons;
        bool empty = at(preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                     at(preprocessing_op_or_punc::COLON) ||
                     at(preprocessing_op_or_punc::COLON_COLON);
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
        } while (accept(preprocessing_op_or_punc::COMMA));
    }
    /* asm goto names at least one label: clang's "expected ':'" and
       "expected identifier" */
    if (seen_goto && section < 4)
        return expected("':' to begin the labels of the asm goto", "ext.gnu");
    if (seen_goto && !labels)
        return expected("a label of the asm goto", "ext.gnu");
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end the asm statement", "ext.gnu");
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the asm statement", "ext.gnu");
    return finish_node(syntax_kind::gnu_asm_statement, mark, first);
}

} // namespace cplusplus
