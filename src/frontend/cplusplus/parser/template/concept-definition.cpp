/*
 * concept-definition.cpp: [temp.concept] Concept definitions, and
 * [temp.deduct.guide] Deduction guides.
 *
 *     concept-definition:
 *         concept concept-name = constraint-expression ;
 *
 *     concept-name:
 *         identifier
 *
 * [temp.constr.decl]:
 *
 *     constraint-expression:
 *         logical-or-expression
 *
 * [temp.concept]/1: "A concept is a template that defines constraints on
 * its template arguments."  /2: "A concept-definition declares a concept.
 * Its identifier becomes a concept-name referring to that concept within
 * its scope."  Its point of declaration is the end of the concept-name
 * (P1787R6 aside, the definition may not refer to itself: /6, semantic).
 *
 * [ext:clang_later_edition_features] CWG2428, which clang applies:
 *
 *     concept-definition:
 *         concept concept-name attribute-specifier-seq = constraint-expression ;
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::concept_definition()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* concept */
    if (!at_identifier())
        return expected("a concept-name", "temp.concept");
    uint32_t name = tokens.identifier(position);
    /* ([temp.param]/14: its head is in error, and it declares nothing) */
    bool declares = !pack_not_last;
    add_token();
    attribute_specifier_seq();
    if (failed())
        return 0;
    /* ([impl.clang]: a concept without its definition is one in error, that
       constrains nothing) */
    if (at(PreprocessingOpOrPunc::Semicolon)) {
        violation("expected '=' after the concept-name", "temp.concept",
                  position);
        if (declares) {
            names.declare(name, NameKind::ConceptName);
            defined_concept = name;
        }
        add_token();
        return finish_node(SyntaxKind::ConceptDefinition, mark, first);
    }
    if (!accept(PreprocessingOpOrPunc::Equal))
        return expected("'=' after the concept-name", "temp.concept");
    if (declares) {
        names.declare(name, NameKind::ConceptName);
        defined_concept = name;
    }
    binary_expression(0); /* logical-or-expression */
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the concept-definition", "temp.concept");
    return finish_node(SyntaxKind::ConceptDefinition, mark, first);
}

/*
 * [temp.deduct.guide]/1:
 *
 *     deduction-guide:
 *         explicit-specifier_opt template-name ( parameter-declaration-clause ) -> simple-template-id ;
 *
 * /3: "The template-name shall be the same identifier as the template-name
 * of the simple-template-id."  A template-name of a class template before
 * '(' and, after the parentheses, '->' is a deduction-guide: no other
 * declaration has that form (a class template's name is no
 * decl-specifier-seq without its arguments in a declaration followed by a
 * trailing-return-type, which needs a placeholder, [dcl.fct]/2).  P0091R3
 * (C++17).
 *
 * [ext:clang_deduction_guide_attributes] clang accepts an
 * attribute-specifier-seq before a deduction-guide, as before other
 * declarations (libc++'s _LIBCPP_CTAD_SUPPORTED_FOR_TYPE writes
 * [[maybe_unused]] there):
 *
 *     deduction-guide:
 *         attribute-specifier-seq explicit-specifier_opt template-name ( parameter-declaration-clause ) -> simple-template-id ;
 *
 * [ext:clang_later_edition_features] CWG2707, which clang applies:
 *
 *     deduction-guide:
 *         attribute-specifier-seq_opt explicit-specifier_opt template-name ( parameter-declaration-clause ) -> simple-template-id requires-clause ;
 */
bool Parser::deduction_guide_follows()
{
    unsigned i = attribute_specifier_seq_end(0);
    if (at(StandardKeyword::Explicit, i)) {
        i++;
        if (at(PreprocessingOpOrPunc::LeftParenthesis, i))
            i = group_end(i);
    }
    if (!at_identifier(i) || !at(PreprocessingOpOrPunc::LeftParenthesis, i + 1))
        return false;
    unsigned after = group_end(i + 1);
    if (!at(PreprocessingOpOrPunc::Arrow, after))
        return false;
    return names.lookup_unqualified(tokens.identifier(position + i)) ==
           NameKind::TemplateName;
}

NodeIndex Parser::deduction_guide()
{
    if (!tokens.files.behavior.has(LanguageFeature::DeductionGuides))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    if (at(StandardKeyword::Explicit)) {
        if (at(PreprocessingOpOrPunc::LeftParenthesis, 1))
            explicit_specifier();
        else
            add_token();
        if (failed())
            return 0;
    }
    add_token(); /* template-name */
    /* ( parameter-declaration-clause ) as a function declarator's
       parameters-and-qualifiers ([dcl.fct]/1), which sema reads the guide's
       function type from; no qualifier follows before the arrow */
    parameters_and_qualifiers(none_value);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Arrow))
        return expected("'->' in the deduction-guide", "temp.deduct.guide");
    if (!at_identifier() || !at(PreprocessingOpOrPunc::Less, 1))
        return expected("a simple-template-id", "temp.deduct.guide");
    size_t id_mark = begin_node();
    TokenIndex id_first = position;
    add_token();
    template_id_rest(id_mark, id_first, SyntaxKind::SimpleTemplateId);
    if (!failed() && at(StandardKeyword::Requires))
        requires_clause();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the deduction-guide", "temp.deduct.guide");
    return finish_node(SyntaxKind::DeductionGuide, mark, first);
}

} // namespace cplusplus

} // extern "C++"
