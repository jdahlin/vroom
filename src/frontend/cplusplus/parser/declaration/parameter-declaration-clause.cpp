/*
 * parameter-declaration-clause.cpp: [dcl.fct] Functions: the parameters of a
 * function declarator.
 *
 *     parameters-and-qualifiers:
 *         ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *             ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * Whether a '(' in an abstract declarator, or a parameter's declarator,
 * starts parameters-and-qualifiers rather than ( ptr-abstract-declarator ).
 * [dcl.ambig.res]/3: "the choice is between the declaration of a parameter
 * of type pointer to function and the declaration of a parameter with
 * redundant parentheses around the declarator-id. The resolution is to
 * consider the type-name as a simple-type-specifier rather than a
 * declarator-id."  So '(' followed by ')', '...' or anything that starts a
 * decl-specifier-seq (a type-name among them) is parameters.
 */
bool Parser::parameters_follow(DeclaratorForm form)
{
    if (!at(PreprocessingOpOrPunc::LeftParenthesis))
        return false;
    /* ( ... pack ): a parameter pack's declarator-id in parentheses
       (int(...pack)[N]), no parameters, which a ... alone ends */
    if (at(PreprocessingOpOrPunc::Ellipsis, 1) && at_identifier(2) &&
        at(PreprocessingOpOrPunc::RightParenthesis, 3))
        return false;
    if (at(PreprocessingOpOrPunc::RightParenthesis, 1) ||
        at(PreprocessingOpOrPunc::Ellipsis, 1))
        return true;
    if (at_gnu_attribute(1)) {
        /* [ext:gnu_attributes] ( __attribute__((cdecl)) * ...: the
           attributes lead a ptr-abstract-declarator, as in the
           parameter void (__cdecl *)(void) */
        unsigned ahead = 1;
        while (at_gnu_attribute(ahead)) {
            if (at(ExtensionKeyword::CallingConvention, ahead)) {
                ahead++; /* [ext:microsoft_calling_convention] a keyword */
                continue;
            }
            if (!at(PreprocessingOpOrPunc::LeftParenthesis, ahead + 1))
                break;
            unsigned depth = 0;
            ahead++;
            do {
                if (at(PreprocessingOpOrPunc::LeftParenthesis, ahead))
                    depth++;
                else if (at(PreprocessingOpOrPunc::RightParenthesis, ahead))
                    depth--;
                else if (peek(ahead).kind == TokenKind::EndOfFile)
                    return true;
                ahead++;
            } while (depth);
        }
        if (at_ptr_operator_at(ahead))
            return false;
    }
    /* [ext:clang_nullability] a calling convention before the ptr-operator,
       void (__cdecl *)(void): a nested declarator, not a parameter */
    if (extension_keyword_of(peek(1)) == ExtensionKeyword::Nullability &&
        at_ptr_operator_at(1))
        return false;
    if (at_attribute_specifier(1))
        return true; /* a parameter's attribute-specifier-seq */
    /* [dcl.mptr]/1: decltype ( ... ) :: * and U :: * start a pointer to
       member (a nested-name-specifier), not a decl-specifier-seq */
    if ((at(StandardKeyword::Decltype, 1) || at_identifier(1)) &&
        at_ptr_operator_at(1))
        return false;
    /* a type-name, not a name the parser cannot classify: (a) with a
       undeclared is a parenthesized declarator-id (unless this is the
       reading in which such a name is a type) */
    position++;
    bool specifier = at_decl_specifier(unknown_names_are_types);
    position--;
    (void)form;
    return specifier;
}

NodeIndex Parser::parameters_and_qualifiers(Optional<ScopeIndex &> parameters)
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    /* [basic.scope.param]/1: "A function parameter (including one appearing
       in a lambda-declarator) or function-local predefined variable has
       function parameter scope. ... If the nearest enclosing function
       declarator is not the declarator of a function definition, the
       potential scope ends at the end of that function declarator": the
       noexcept-specifier is in it, and so is the trailing-return-type
       (declarator.cpp enters the scope again for it) */
    struct ParameterScope {
        DeclaredNames &names;
        ~ParameterScope()
        {
            names.leave();
        }
    } scope{names};
    ScopeIndex made = names.enter(ScopeKind::FunctionPrototype);
    if (parameters)
        parameters.value() = made;
    explicit_object_clause = true;
    bool placeholder = false;
    parameter_declaration_clause(placeholder);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to close the parameters", "dcl.fct");
    cv_qualifier_seq();
    /* ref-qualifier: & or && */
    if (!accept(PreprocessingOpOrPunc::Ampersand))
        accept(PreprocessingOpOrPunc::AmpersandAmpersand);
    if (at(StandardKeyword::Noexcept)) {
        noexcept_specifier();
        if (failed())
            return 0;
    } else if (at(StandardKeyword::Throw)) {
        /* C++14's parameters-and-qualifiers has exception-specification_opt
           here, a dynamic-exception-specification or noexcept-specifier */
        dynamic_exception_specification();
        if (failed())
            return 0;
    }
    attribute_specifier_seq(true);
    if (failed())
        return 0;
    return finish_node(
        SyntaxKind::ParametersAndQualifiers, mark, first,
        SyntaxFacts().with(SyntaxFact::PlaceholderParameter, placeholder));
}

/*
 *     parameter-declaration-clause:
 *         parameter-declaration-list_opt ..._opt
 *         parameter-declaration-list , ...
 *
 *     parameter-declaration-list:
 *         parameter-declaration
 *         parameter-declaration-list , parameter-declaration
 *
 * Nothing when the clause is empty.  Sets placeholder when a parameter's
 * decl-specifier-seq has one ([dcl.fct]/18).
 */
NodeIndex Parser::parameter_declaration_clause(Optional<bool &> placeholder)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool explicit_object = explicit_object_clause;
    explicit_object_clause = false;
    if (at(PreprocessingOpOrPunc::RightParenthesis))
        return 0;
    if (accept(PreprocessingOpOrPunc::Ellipsis))
        return finish_node(SyntaxKind::ParameterDeclarationClause, mark, first);
    size_t list_mark = begin_node();
    TokenIndex list_first = position;
    unsigned count = 0;
    bool ellipsis = false;
    bool certain = false;
    for (;;) {
        /* (the analysis says that a later one is none) */
        explicit_object_ok = explicit_object;
        parameter_declaration(placeholder, certain);
        if (failed())
            return 0;
        count++;
        if (at(PreprocessingOpOrPunc::Comma) &&
            at(PreprocessingOpOrPunc::Ellipsis, 1)) {
            if (count > 1)
                finish_node(SyntaxKind::ParameterDeclarationList, list_mark,
                            list_first);
            add_token();
            add_token();
            ellipsis = true;
            break;
        }
        if (!accept(PreprocessingOpOrPunc::Comma))
            break;
    }
    if (!ellipsis) {
        if (count > 1)
            finish_node(SyntaxKind::ParameterDeclarationList, list_mark,
                        list_first);
        /* parameter-declaration-list ...: [dcl.fct]/4 "Where syntactically
           correct and where ... is not part of an abstract-declarator, , ...
           is synonymous with ..." */
        ellipsis = accept(PreprocessingOpOrPunc::Ellipsis);
    }
    if (!ellipsis)
        return 0; /* parameter-declaration-list alone passes through */
    return finish_node(SyntaxKind::ParameterDeclarationClause, mark, first);
}

/*
 * Whether a name at `ahead` after a ptr-operator is declared nowhere: in
 * A::b &x, A::b *x and A::b &&x no operand of an expression, so a declarator-id
 * ([dcl.ambig.res]/1).
 */
bool Parser::operand_undeclared(unsigned ahead)
{
    if (!at(PreprocessingOpOrPunc::Ampersand, ahead) &&
        !at(PreprocessingOpOrPunc::AmpersandAmpersand, ahead) &&
        !at(PreprocessingOpOrPunc::Star, ahead))
        return false;
    return at_identifier(ahead + 1) &&
           (at(PreprocessingOpOrPunc::Comma, ahead + 2) ||
            at(PreprocessingOpOrPunc::RightParenthesis, ahead + 2)) &&
           undeclared_for_certain(tokens.identifier(position + ahead + 1),
                                  true);
}

/*
 *     parameter-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq declarator = initializer-clause
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt = initializer-clause
 *
 * [dcl.fct.default]/1: "If an initializer-clause is specified in a
 * parameter-declaration this initializer-clause is used as a default
 * argument."
 */
NodeIndex Parser::parameter_declaration(Optional<bool &> placeholder,
                                        Optional<bool &> certain)
{
    bool explicit_object = explicit_object_ok;
    explicit_object_ok = false;
    size_t mark = begin_node();
    TokenIndex first = position;
    {
        /* [ext.gnu] clang: in a parameter-declaration the standard's
           attribute-specifiers come before GCC's */
        FlagSet ordered(standard_attributes_first, true);
        attribute_specifier_seq();
    }
    if (failed())
        return 0;
    /* C++23's explicit object parameter (P0847R7: parameter-declaration:
       attribute-specifier-seq_opt this_opt decl-specifier-seq declarator,
       [dcl.fct]/6 of n4861's successor) is not C++20's grammar: the
       parser keeps `this` as a token of the parameter-declaration; which
       parameter it may be and what it means are the analysis's
       ([dcl.fct]/6 of C++23: the first parameter of a member function) */
    if (at(StandardKeyword::This)) {
        /* only a parameter of a function's declarator.  In a
           template too: what is not analysed before instantiation is
           refused then (parameter_declaration's analysis); a
           redeclaration that conflicts ([over.load]/2.2) in a template
           never instantiated goes unreported */
        if (!explicit_object)
            return beyond_this_step();
        add_token();
    }
    DeclSpecifierFacts specifiers;
    /* [temp.res]/5: where the parameter's context says (a member's,
       a requires-expression's, a template-parameter's ...) */
    /* ([ext.clang] a parameter's in the earlier editions too) */
    specifiers.implicit_typename = parameters_implicit_typename;
    specifiers.of_parameter = true;
    specifiers.after_parameter = certain && certain.value();
    const uint64_t dependent_before = names.dependent_found;
    decl_specifier_seq(specifiers, false);
    if (failed())
        return 0;
    if (!specifiers.node)
        return expected("a decl-specifier-seq", "dcl.fct");
    /* (a type and no ( after it: T(x) is an expression too; a name taken for
       a type's tells nothing) */
    if (certain && !unknown_names_are_types &&
        !at(PreprocessingOpOrPunc::LeftParenthesis))
        certain.value() = true;
    if (specifiers.auto_type)
        return auto_type_misplaced(specifiers.auto_type);
    if (placeholder && specifiers.placeholder)
        placeholder.value() = true;
    /* [dcl.typedef]/1: "it shall not be used in the decl-specifier-seq of
       a parameter-declaration" */
    if (specifiers.typedef_)
        return violates("no typedef in a parameter-declaration", "dcl.typedef",
                        specifiers.typedef_at);
    DeclaratorFacts facts;
    declarator(DeclaratorForm::Either, facts);
    if (failed())
        return 0;
    if (at(StandardKeyword::Requires) &&
        !misplaced_requires_clause(
            "trailing requires clause can only be used when declaring a "
            "function"))
        return 0;
    /* [basic.scope.pdecl]/9: "The point of declaration for a template
       parameter is immediately after its complete template-parameter."
       (bool B = B<T>::value) */
    const bool named = facts.name && !facts.qualified_id;
    /* [temp.dep.expr]/3: a name declared with a dependent type is
       type-dependent, and a placeholder stands for an invented template
       parameter ([dcl.fct]/18): X<decltype(x)>::f(&x); is a call */
    const bool dependent =
        specifiers.placeholder || names.dependent_found != dependent_before;
    const bool of_template =
        names.kind_of(names.current()) == ScopeKind::TemplateParameter;
    if (named && !of_template)
        names.declare_in(names.current(), facts.name, NameKind::Other, 0,
                         dependent);
    if (accept(PreprocessingOpOrPunc::Equal)) {
        /* [temp.res]/5: not in a default argument */
        FlagSet implicit(parameters_implicit_typename, false);
        if (list_initialization_missing())
            return 0;
        if (at(PreprocessingOpOrPunc::RightParenthesis) ||
            at(PreprocessingOpOrPunc::Comma)) {
            /* (a recovery point: the function is declared all the same; of a
               class read in two passes the second says it) */
            if (!collecting_members || deferring)
                violation("expected an expression", "expr.prim", position);
        } else if (collecting_members) {
            /* a default argument is a complete-class context
               ([class.mem]/6): not read in the first pass over the
               member-specification (member-declaration.cpp) */
            static constexpr auto stops = std::to_array<PreprocessingOpOrPunc>(
                {PreprocessingOpOrPunc::Comma,
                 PreprocessingOpOrPunc::RightParenthesis,
                 PreprocessingOpOrPunc::Ellipsis});
            const TokenIndex skipped = position;
            const NodeIndex n = unparsed_until(stops.data(), 3);
            if (deferring && !failed())
                defer(DeferredKind::DefaultArgument, n, skipped);
        } else if (member_declarator_context) {
            CompleteClassContext context(names);
            initializer_clause();
        } else {
            initializer_clause();
        }
        if (failed())
            return 0;
    }
    if (named && of_template)
        names.declare_in(names.current(), facts.name, NameKind::Other, 0,
                         dependent);
    return finish_node(SyntaxKind::ParameterDeclaration, mark, first,
                       plain_since(mark));
}

} // namespace cplusplus

} // extern "C++"
