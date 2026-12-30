/*
 * generic-selection.cpp: [ext:clang_generic_selection] (clang Language
 * Extensions, C11 generic selections): C11 6.5.1.1's _Generic in C++, which
 * a type-id may control too:
 *
 *     primary-expression:
 *         clang-generic-selection
 *
 *     clang-generic-selection:
 *         _Generic ( assignment-expression , clang-generic-association-list )
 *         _Generic ( type-id , clang-generic-association-list )
 *
 *     clang-generic-association:
 *         type-id : assignment-expression
 *         default : assignment-expression
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* a type-id that the ',' follows; none: an assignment-expression is there */
bool Parser::generic_controlling_type()
{
    TentativeParse attempt(*this);
    type_id();
    if (failed() || !at(PreprocessingOpOrPunc::Comma))
        return false;
    attempt.commit();
    return true;
}

NodeIndex Parser::clang_generic_association()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(StandardKeyword::Default))
        add_token();
    else
        type_id();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Colon))
        return expected("':' after the type of a generic association",
                        "ext.clang");
    assignment_expression();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::ClangGenericAssociation, mark, first);
}

NodeIndex Parser::clang_generic_selection()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* _Generic */
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after _Generic", "ext.clang");
    FlagSet greater(greater_is_operator, true);
    if (!generic_controlling_type())
        assignment_expression();
    if (failed())
        return 0;
    if (!at(PreprocessingOpOrPunc::Comma))
        return expected("',' after what controls _Generic", "ext.clang");
    while (accept(PreprocessingOpOrPunc::Comma)) {
        clang_generic_association();
        if (failed())
            return 0;
    }
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to end _Generic", "ext.clang");
    return finish_node(SyntaxKind::ClangGenericSelection, mark, first);
}

} // namespace cplusplus

} // extern "C++"
