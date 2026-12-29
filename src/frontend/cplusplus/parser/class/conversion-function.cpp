/*
 * conversion-function.cpp: [class.conv.fct] Conversion functions.
 *
 *     conversion-function-id:
 *         operator conversion-type-id
 *
 *     conversion-type-id:
 *         type-specifier-seq conversion-declarator_opt
 *
 *     conversion-declarator:
 *         ptr-operator conversion-declarator_opt
 *
 * [class.conv.fct]/3: "The conversion-type-id shall not represent a
 * function type nor an array type.  The conversion-type-id in a
 * conversion-function-id is the longest sequence of tokens that could
 * possibly form a conversion-type-id."  So every ptr-operator after the
 * type-specifier-seq is the conversion-declarator's (operator int*() is
 * operator (int*) ()), and a '(' or '[' after it is not.  The
 * conversion-function-id itself is made by operator-function.cpp.
 *
 * Analysed: a conversion function declared or defined in its class (/1;
 * explicit, /2), one name for all of them told apart by type; the choice
 * of one by [over.match.conv] for an initialization of an object of
 * non-class type ([dcl.init]/17.7), a reference to one
 * ([dcl.init.ref]/5), a contextual conversion to bool and an implicit
 * conversion sequence of overload resolution ([over.ics.user]), also by
 * the conversion functions of the bases (/4: inherited, unless hidden).
 * Not analysed: a definition outside the class, a virtual one, conversion
 * function templates, [over.match.copy]'s and
 * [over.match.ref]'s candidate sets where they differ, and built-in
 * operator candidates ([over.built]) for an operand of such a class.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::conversion_type_id()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    DeclSpecifierFacts specifiers;
    specifiers.type_specifier_seq = true;
    specifiers.definitions_parsed = true;
    /* CWG2413: a conversion-type-id is a type-id-only context (C++20,
       with [temp.res]/5) */
    specifiers.implicit_typename = typename_implied();
    {
        /* [basic.lookup.unqual]/8: the names of A::operator DV's
           conversion-type-id are looked up in A, which the parser does not:
           in a type-only context one it does not know is a type's */
        ScopedValue<bool> as_types(unknown_names_are_types, true);
        decl_specifier_seq(specifiers, true);
    }
    if (failed())
        return 0;
    /* (a punctuator other than :: starts no type-specifier-seq,
       whatever the names before it are: operator(T (&)[N])()) */
    if (!specifiers.node && peek().kind == TokenKind::OperatorOrPunctuator &&
        !at(PreprocessingOpOrPunc::ColonColon))
        return violates_whatever_the_names(
            "a type-specifier-seq after operator", "class.conv.fct", position);
    if (!specifiers.node)
        return expected("a type-specifier-seq after operator",
                        "class.conv.fct");
    size_t declarator_mark = begin_node();
    unsigned operators = 0;
    while (at_ptr_operator()) {
        /* before C++11 (N2118) && is no ptr-operator: in
           &C::operator int && x it is the logical and */
        if (at(PreprocessingOpOrPunc::AmpersandAmpersand) &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            break;
        Derivation kind = Derivation::None;
        ptr_operator(&kind);
        if (failed())
            return 0;
        operators++;
    }
    /* conversion-declarator: ptr-operator conversion-declarator_opt, so
       each ptr-operator but the last has the rest as its
       conversion-declarator; one ptr-operator alone passes through */
    for (unsigned i = operators; i-- > 1;) {
        size_t from = declarator_mark + i - 1;
        finish_node(SyntaxKind::ConversionDeclarator, from,
                    tree[pending[from].node()].first_token);
    }
    if (!operators && pending.size() == mark + 1)
        return 0; /* a type-specifier-seq alone passes through */
    return finish_node(SyntaxKind::ConversionTypeId, mark, first);
}

} // namespace cplusplus

} // extern "C++"
