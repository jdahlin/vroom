/*
 * template-declaration.cpp: [temp.pre] Templates: preamble, with
 * [temp.expl.spec]'s explicit-specialization and [temp.explicit]'s
 * explicit-instantiation, which begin with the same keyword.
 *
 *     template-declaration:
 *         template-head declaration
 *         template-head concept-definition
 *
 *     template-head:
 *         template < template-parameter-list > requires-clause_opt
 *
 *     template-parameter-list:
 *         template-parameter
 *         template-parameter-list , template-parameter
 *
 *     requires-clause:
 *         requires constraint-logical-or-expression
 *
 *     constraint-logical-or-expression:
 *         constraint-logical-and-expression
 *         constraint-logical-or-expression || constraint-logical-and-expression
 *
 *     constraint-logical-and-expression:
 *         primary-expression
 *         constraint-logical-and-expression && primary-expression
 *
 * [temp.expl.spec]/1:
 *
 *     explicit-specialization:
 *         template < > declaration
 *
 * [temp.explicit]/2:
 *
 *     explicit-instantiation:
 *         extern_opt template declaration
 *
 * Scopes: [basic.scope.temp]/1, "The declarative region of the name of
 * a template parameter of a template template-parameter is the smallest
 * template-parameter-list in which the name was introduced", and /2: "The
 * declarative region of the name of a template parameter of a template is
 * the smallest template-declaration in which the name was introduced."
 * The template's own name belongs to the scope around the template-head
 * (declared_names::declaring_scope), as a template ([temp.pre]/1), and the
 * template-parameter scope is searched after a member's class when an
 * out-of-class definition's declarator-id puts the names in the class
 * ([temp.local]/8).
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{

/* RAII: a template-parameter scope searched by every lookup while the
   template-declaration that made it is parsed */
struct TemplateParametersInEffect {
    DeclaredNames &names;
    TemplateParametersInEffect(DeclaredNames &names, ScopeIndex region)
        : names(names)
    {
        names.push_template_parameters(region);
    }
    ~TemplateParametersInEffect()
    {
        names.pop_template_parameters();
    }
    TemplateParametersInEffect(const TemplateParametersInEffect &) = delete;
    TemplateParametersInEffect &
    operator=(const TemplateParametersInEffect &) = delete;
};

} // namespace

/*
 * At template: a template-declaration (template <, then a parameter), an
 * explicit-specialization (template < >) or an explicit-instantiation
 * (template not followed by <).
 */
NodeIndex Parser::template_declaration(NodeIndex (Parser::*declaration)())
{
    if (!at(PreprocessingOpOrPunc::Less, 1))
        return explicit_instantiation(declaration);
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(PreprocessingOpOrPunc::Greater, 2)) {
        /* [temp.expl.spec]/1: template < > declaration.  The declaration
           declares no template: its name is a template-id or names one
           already declared */
        add_token();
        add_token();
        add_token();
        ScopedValue<Optional<ScopeIndex>> none(template_scope, none_value);
        ScopedValue<Optional<ScopeIndex>> single(single_declarator_scope,
                                                 names.declaring_scope());
        FlagSet explicit_(explicit_declaration, true);
        FlagSet not_instantiation(explicit_instantiation_, false);
        (this->*declaration)();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::ExplicitSpecialization, mark, first);
    }
    DeclarativeRegion parameters(names, ScopeKind::TemplateParameter);
    TemplateParametersInEffect in_effect(names, names.current());
    undeclared_constraint = none_value;
    const size_t outer_defaults = default_types.size();
    template_head();
    if (failed())
        return 0;
    Optional<TokenIndex> undeclared = undeclared_constraint;
    /* [temp.pre]/2: the declaration of a template-declaration declares
       something: a static_assert-declaration does not (clang: "a
       static_assert declaration cannot be a template") */
    if (at(StandardKeyword::StaticAssert))
        return violates("a declaration that declares a name in a "
                        "template-declaration",
                        "temp.pre", position);
    ScopedValue<Optional<ScopeIndex>> scope(template_scope,
                                            names.declaring_scope());
    ScopedValue<Optional<ScopeIndex>> single(single_declarator_scope,
                                             names.declaring_scope());
    /* (after template <>, the explicit specialization of a class template's
       member template, [temp.expl.spec]/15) */
    FlagSet not_explicit(explicit_declaration, explicit_declaration);
    FlagSet not_instantiation(explicit_instantiation_, false);
    if (at(StandardKeyword::Concept))
        concept_definition();
    else
        (this->*declaration)();
    /* ([impl.clang]: what follows a requires-clause in error is not read) */
    if (failed() && undeclared) {
        failure = {};
        return violates_whatever_the_names(
            "a declared name in a requires-clause, not an undeclared name",
            "basic.lookup.unqual", *undeclared);
    }
    default_types.truncate(outer_defaults);
    if (failed())
        return 0;
    return finish_node(SyntaxKind::TemplateDeclaration, mark, first);
}

/*
 * [temp.explicit]/2: extern_opt template declaration.  "An explicit
 * instantiation definition" and "an explicit instantiation declaration"
 * (with extern, N1987, C++11; before it [ext.gnu], P9's).  The declaration
 * names a specialization that is declared already: it declares nothing
 * new (declared_names keeps a template's kind, declare_in).
 */
NodeIndex Parser::explicit_instantiation(NodeIndex (Parser::*declaration)())
{
    size_t mark = begin_node();
    TokenIndex first = position;
    /* ([ext.gnu]: before C++11 too) */
    if (at(StandardKeyword::Extern))
        add_token();
    add_token(); /* template */
    ScopedValue<Optional<ScopeIndex>> none(template_scope, none_value);
    ScopedValue<Optional<ScopeIndex>> single(single_declarator_scope,
                                             names.declaring_scope());
    FlagSet explicit_(explicit_declaration, true);
    FlagSet instantiation(explicit_instantiation_, true);
    /* [temp.explicit]/3: the declaration is no explicit-instantiation, an
       explicit-specialization or a template-declaration of its own */
    if (at(StandardKeyword::Template))
        return expected("a declaration after template", "temp.explicit");
    /* [dcl.attr.grammar]/5 as clang reads it: no attribute-specifier-seq
       begins an explicit instantiation's declaration; a GNU attribute is
       not one ([ext.gnu]: it is a decl-specifier, as in the declaration
       libc++ writes, extern template __attribute__((visibility(...))) ...) */
    if (at_attribute_specifier() && !at_gnu_attribute(0))
        return violates("no attribute-specifier-seq in an explicit "
                        "instantiation",
                        "temp.explicit", position);
    (this->*declaration)();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::ExplicitInstantiation, mark, first);
}

bool Parser::template_declarator_violates(const DeclSpecifierFacts &specifiers,
                                          bool first)
{
    if (names.declaring_scope() != single_declarator_scope)
        return false;
    if (!first) {
        violates("at most one declarator in a template-declaration, "
                 "explicit-specialization or explicit-instantiation",
                 "temp.pre", position);
        return true;
    }
    /* "When such a declaration is used to declare a class template, no
       declarator is permitted." */
    if (template_scope == names.declaring_scope() && specifiers.declares_type &&
        !specifiers.elaborated) {
        violates("no declarator after a class template's definition",
                 "temp.pre", position);
        return true;
    }
    return false;
}

NodeIndex Parser::template_head()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* template */
    if (!accept(PreprocessingOpOrPunc::Less))
        return expected("'<' after template", "temp.pre");
    {
        /* [temp.param]/16: "When parsing a default template-argument for a
           non-type template-parameter, the first non-nested > is taken as
           the end of the template-parameter-list rather than a greater-than
           operator." */
        FlagSet greater(greater_is_operator, false);
        /* [class.mem]/6: a default template-argument is no complete-class
           context, so a member template's is read in the first pass over
           the member-specification too (member-declaration.cpp) */
        FlagSet collecting(collecting_members, false);
        if (at_closing_angle())
            return expected("a template-parameter", "temp.pre");
        template_parameter_list();
        if (failed())
            return 0;
    }
    if (!accept_closing_angle())
        return expected("'>' to end the template-parameter-list", "temp.pre");
    if (at(StandardKeyword::Requires)) {
        requires_clause();
        if (failed())
            return 0;
    }
    return finish_node(SyntaxKind::TemplateHead, mark, first);
}

NodeIndex Parser::template_parameter_list()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    unsigned count = 0;
    bool pack_before = false;
    for (;;) {
        template_parameter();
        if (failed())
            return 0;
        count++;
        TokenIndex last = position - 1;
        if (tokens[last].kind == TokenKind::Identifier)
            last--;
        bool pack = is_operator(tokens[last], PreprocessingOpOrPunc::Ellipsis);
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
        pack_before = pack_before || pack;
    }
    /* (a template template-parameter's own list is read before) */
    pack_not_last = pack_before;
    if (count == 1)
        return 0;
    return finish_node(SyntaxKind::TemplateParameterList, mark, first);
}

/*
 * [temp.pre]/9: "A requires-clause ... introduces a constraint-expression
 * that results from interpreting the constraint-logical-or-expression as a
 * constraint-expression."  Its operands are primary-expressions, so
 * requires f(x) and requires !C<T> are not this grammar ([temp.pre]/... a
 * parenthesized expression is).  P0734R0 (C++20).
 */
NodeIndex Parser::requires_clause(bool of_lambda)
{
    if (!tokens.files.behavior.has(LanguageFeature::Concepts))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* requires */
    constraint_logical_or_expression(of_lambda);
    if (failed())
        return 0;
    return finish_node(SyntaxKind::RequiresClause, mark, first);
}

NodeIndex Parser::constraint_logical_or_expression(bool of_lambda)
{
    FlagSet greater(greater_is_operator, true);
    /* clang's reading of [temp.pre]/9: a primary-expression followed by
       what would continue an expression (a binary operator other than &&
       and ||, a postfix operator, or a type's braced-init-list) needs
       parentheses */
    auto primary = [&]() -> NodeIndex {
        TokenIndex at_first = position;
        unsigned length = 0;
        if (at_identifier() && at(PreprocessingOpOrPunc::Less, 1) &&
            undeclared_for_certain(tokens.identifier(position), true, true))
            undeclared_constraint = position;
        /* a dependent qualified name without typename names a value
           ([temp.res]/5), so T::v { is no braced-init-list of a type */
        bool type = at_identifier() &&
                    classify_name(0, &length, false) == NameClass::Type;
        NodeIndex n = primary_expression();
        if (failed())
            return 0;
        /* a postfix operator continues no constraint-logical-and-expression
           whatever the names are: in a declarator, a trailing-return-type
           after the requires-clause is clang's "trailing return type must
           appear before trailing requires clause" ([dcl.decl]/1); after a
           lambda's template-parameter-list it is the lambda-declarator's
           (P1102R2) */
        if (at(PreprocessingOpOrPunc::Arrow) && !of_lambda)
            return violates_whatever_the_names(
                "a trailing-return-type before the requires-clause", "dcl.decl",
                position);
        if (at(PreprocessingOpOrPunc::Dot) ||
            at(PreprocessingOpOrPunc::PlusPlus) ||
            at(PreprocessingOpOrPunc::MinusMinus))
            return violates_whatever_the_names(
                "parentheses around a postfix-expression in a "
                "requires-clause",
                "temp.pre", at_first);
        if ((binary_operator_follows() &&
             !at(PreprocessingOpOrPunc::AmpersandAmpersand) &&
             !at(PreprocessingOpOrPunc::BarBar)) ||
            (at(PreprocessingOpOrPunc::LeftBracket) &&
             !at_attribute_specifier()) ||
            (type && position == at_first + length &&
             at(PreprocessingOpOrPunc::LeftBrace)))
            return violates("parentheses around an expression that is no "
                            "primary-expression in a requires-clause",
                            "temp.pre", at_first);
        return n;
    };
    auto and_expression = [&]() -> NodeIndex {
        size_t mark = begin_node();
        TokenIndex first = position;
        NodeIndex n = primary();
        if (failed())
            return 0;
        while (accept(PreprocessingOpOrPunc::AmpersandAmpersand)) {
            primary();
            if (failed())
                return 0;
            n = finish_node(SyntaxKind::ConstraintLogicalAndExpression, mark,
                            first);
        }
        return n;
    };
    size_t mark = begin_node();
    TokenIndex first = position;
    NodeIndex n = and_expression();
    if (failed())
        return 0;
    while (accept(PreprocessingOpOrPunc::BarBar)) {
        and_expression();
        if (failed())
            return 0;
        n = finish_node(SyntaxKind::ConstraintLogicalOrExpression, mark, first);
    }
    return n;
}

} // namespace cplusplus

} // extern "C++"
