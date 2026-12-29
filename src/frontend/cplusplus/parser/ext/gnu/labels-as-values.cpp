/*
 * labels-as-values.cpp: [ext:gnu_labels_as_values] (GCC manual 6.3,
 * Labels as Values): "You can get the address of a label defined in the
 * current function (or a containing function) with the unary operator
 * '&&'.  The value has type void *."  "To use these values, you need to be
 * able to jump to one.  This is done with the computed goto statement":
 *
 *     unary-expression:
 *         gnu-label-address
 *
 *     gnu-label-address:
 *         && identifier
 *
 *     jump-statement:
 *         gnu-computed-goto
 *
 *     gnu-computed-goto:
 *         goto * expression ;
 *
 * && followed by an identifier is otherwise no expression's beginning.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::gnu_label_address()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* && */
    add_token(); /* identifier */
    return finish_node(SyntaxKind::GnuLabelAddress, mark, first);
}

/* after goto, at the '*' */
NodeIndex Parser::gnu_computed_goto(size_t mark, TokenIndex first)
{
    add_token(); /* * */
    expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the computed goto", "ext.gnu");
    return finish_node(SyntaxKind::GnuComputedGoto, mark, first);
}

/*
 * [ext:gnu_local_labels] (GCC manual 6.4, Locally Declared Labels): "GCC
 * allows you to declare local labels in any nested block scope ...
 * __label__ label1, label2, ...;":
 *
 *     statement:
 *         gnu-local-label-declaration
 *
 *     gnu-local-label-declaration:
 *         __label__ gnu-local-label-list ;
 *
 *     gnu-local-label-list:
 *         identifier
 *         gnu-local-label-list , identifier
 *
 * The names are labels of the block; a nested block's declaration of the
 * same name hides them (sema: SemanticAnalysis::label_name).
 */
NodeIndex Parser::gnu_local_label_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __label__ */
    do {
        if (!at_identifier())
            return expected("a label name after __label__", "ext.gnu");
        add_token();
    } while (accept(PreprocessingOpOrPunc::Comma));
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the local label declaration", "ext.gnu");
    return finish_node(SyntaxKind::GnuLocalLabelDeclaration, mark, first);
}

} // namespace cplusplus

} // extern "C++"
