/*
 * labeled-statement.cpp: [stmt.label] Labeled statement.
 *
 *     labeled-statement:
 *         attribute-specifier-seq_opt identifier : statement
 *         attribute-specifier-seq_opt case constant-expression : statement
 *         attribute-specifier-seq_opt default : statement
 *
 * [stmt.label]/1: "The optional attribute-specifier-seq appertains to the
 * label."  P2324R2 (C++23) lets a label end a compound-statement; before
 * it that is [ext.clang] clang's extension, P9's.
 */
#include "ambiguity-resolution.h"

namespace cplusplus
{

node_index parser::labeled_statement()
{
    size_t mark = begin_node();
    token_index first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (accept(standard_keyword::case_)) {
        constant_expression();
        if (failed())
            return 0;
        if (accept(preprocessing_op_or_punc::ELLIPSIS)) {
            /* [ext.gnu] a case range, case lo ... hi: */
            constant_expression();
            if (failed())
                return 0;
        }
    } else {
        add_token(); /* default, or the identifier */
    }
    if (!accept(preprocessing_op_or_punc::COLON))
        return expected("':' after the label", "stmt.label");
    if (at(preprocessing_op_or_punc::RIGHT_BRACE)) {
        if (!tokens.files.behavior.has(language_feature::labels_anywhere))
            return beyond_this_step();
    } else {
        /* [implimits]: a run of case labels (case A: case B: ... s;, a
           thousand in clang's generated arm_sme_streaming_attrs.inc) nests
           in the grammar only: the next label's statement takes no level of
           its own */
        bool label_follows =
            (at(standard_keyword::case_) || at(standard_keyword::default_)) &&
            nesting;
        if (label_follows)
            nesting--;
        statement();
        if (label_follows)
            nesting++;
        if (failed())
            return 0;
    }
    return finish_node(syntax_kind::labeled_statement, mark, first);
}

} // namespace cplusplus
