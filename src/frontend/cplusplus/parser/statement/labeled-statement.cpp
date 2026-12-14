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

NodeIndex Parser::labeled_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return nullptr;
    if (accept(StandardKeyword::Case)) {
        constant_expression();
        if (failed())
            return nullptr;
        if (accept(PreprocessingOpOrPunc::Ellipsis)) {
            /* [ext.gnu] a case range, case lo ... hi: */
            constant_expression();
            if (failed())
                return nullptr;
        }
    } else {
        add_token(); /* default, or the identifier */
    }
    if (!accept(PreprocessingOpOrPunc::Colon))
        return expected("':' after the label", "stmt.label");
    if (at(PreprocessingOpOrPunc::RightBrace)) {
        if (!tokens.files.behavior.has(LanguageFeature::LabelsAnywhere))
            return beyond_this_step();
    } else {
        /* [implimits]: a run of case labels (case A: case B: ... s;, a
           thousand in clang's generated arm_sme_streaming_attrs.inc) nests
           in the grammar only: the next label's statement takes no level of
           its own */
        bool label_follows =
            (at(StandardKeyword::Case) || at(StandardKeyword::Default)) &&
            nesting;
        if (label_follows)
            nesting--;
        statement();
        if (label_follows)
            nesting++;
        if (failed())
            return nullptr;
    }
    return finish_node(SyntaxKind::LabeledStatement, mark, first);
}

} // namespace cplusplus
