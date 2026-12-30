/*
 * template-parameter.cpp: [temp.param] Template parameters.
 *
 *     template-parameter:
 *         type-parameter
 *         parameter-declaration
 *
 *     type-parameter:
 *         type-parameter-key ..._opt identifier_opt
 *         type-parameter-key identifier_opt = type-id
 *         type-constraint ..._opt identifier_opt
 *         type-constraint identifier_opt = type-id
 *         template-head type-parameter-key ..._opt identifier_opt
 *         template-head type-parameter-key identifier_opt = id-expression
 *
 *     type-parameter-key:
 *         class
 *         typename
 *
 *     type-constraint:
 *         nested-name-specifier_opt concept-name
 *         nested-name-specifier_opt concept-name < template-argument-list_opt >
 *
 * [temp.param]/2: "There is no semantic difference between class and
 * typename in a type-parameter-key. typename followed by an
 * unqualified-id names a template type parameter. typename followed by a
 * qualified-id denotes the type in a non-type parameter-declaration. A
 * template-parameter of the form class identifier is a type-parameter."
 * So a key is a type-parameter's when ..., an identifier, ',', '>' or '='
 * follow it, and otherwise begins a parameter-declaration (class X* p,
 * typename T::type n).  A type-constraint followed by auto or decltype is
 * a placeholder-type-specifier, so the parameter is a parameter-declaration
 * ([dcl.spec.auto]).
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{

/* after a type-parameter-key or type-constraint at tokens[ahead]: ..._opt
   identifier_opt, then what ends a type-parameter */
bool type_parameter_follows(Parser &p, unsigned ahead)
{
    if (p.at(PreprocessingOpOrPunc::Ellipsis, ahead))
        ahead++;
    if (p.at_identifier(ahead))
        ahead++;
    if (p.at(PreprocessingOpOrPunc::Comma, ahead) ||
        p.at(PreprocessingOpOrPunc::Equal, ahead))
        return true;
    TokenIndex saved = p.position;
    p.position += ahead;
    bool closing = p.at_closing_angle();
    p.position = saved;
    return closing;
}

/* ..._opt identifier_opt, = default_opt of a type-parameter whose key,
   constraint or template-head is pending since mark: the identifier is a
   template parameter of kind */
NodeIndex type_parameter_rest(Parser &p, size_t mark, TokenIndex first,
                              NameKind kind, bool template_template)
{
    bool pack = false;
    if (p.at(PreprocessingOpOrPunc::Ellipsis)) {
        p.add_token();
        pack = true;
    }
    uint32_t name = 0;
    if (p.at_identifier()) {
        name = p.tokens.identifier(p.position);
        p.add_token();
    }
    if (p.at(PreprocessingOpOrPunc::Equal)) {
        /* the grammar has no default for a pack ([temp.param]/14) */
        if (pack)
            return p.expected("no default argument for a template parameter "
                              "pack",
                              "temp.param");
        p.add_token();
        if (template_template) {
            /* [temp.arg.template]/1: "A template-argument for a template
               template-parameter shall be the name of a class template or
               an alias template" */
            if (p.at_identifier() &&
                !p.at(PreprocessingOpOrPunc::ColonColon, 1) &&
                !p.at(PreprocessingOpOrPunc::Less, 1)) {
                NameKind found =
                    p.names.lookup_unqualified(p.tokens.identifier(p.position));
                if (found != NameKind::TemplateName &&
                    found != NameKind::NotDeclared)
                    return p.violates("a class template or alias template as "
                                      "a template template-parameter's "
                                      "default",
                                      "temp.arg.template", p.position);
            }
            p.id_expression(false);
        } else {
            /* [temp.res]/5: a default argument of a type-parameter is a
               type-id-only context */
            FlagSet only(p.type_id_only, true);
            const TokenIndex default_first = p.position;
            p.type_id();
            p.default_types.append(
                {.name = name, .first = default_first, .end = p.position});
        }
        if (p.failed())
            return 0;
    }
    /* [basic.scope.pdecl]/9: "The point of declaration for a template
       parameter is immediately after its complete template-parameter." */
    if (name)
        p.names.declare_template_parameter(name, kind);
    return p.finish_node(SyntaxKind::TypeParameter, mark, first);
}

} // namespace

NodeIndex Parser::template_parameter()
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(StandardKeyword::Template)) {
        /* a template template-parameter: its own parameters are in a
           template-parameter scope of their own ([basic.scope.temp]/1) */
        {
            DeclarativeRegion inner(names, ScopeKind::TemplateParameter);
            template_head();
            if (failed())
                return 0;
        }
        if (at(StandardKeyword::Typename)) {
            /* N4051 (C++17); before it [ext.clang], P9's */
            if (!b.has(LanguageFeature::TypenameTemplateTemplateParameters))
                return beyond_this_step();
        } else if (!at(StandardKeyword::Class)) {
            return expected("class or typename after the template-head",
                            "temp.param");
        }
        add_token();
        return type_parameter_rest(*this, mark, first, NameKind::TemplateName,
                                   true);
    }
    if ((at(StandardKeyword::Class) || at(StandardKeyword::Typename)) &&
        type_parameter_follows(*this, 1)) {
        add_token();
        return type_parameter_rest(*this, mark, first, NameKind::TypeName,
                                   false);
    }
    unsigned length = 0;
    if (type_constraint_follows(0, &length) &&
        !at(StandardKeyword::Auto, length) &&
        !at(StandardKeyword::Decltype, length)) {
        type_constraint();
        if (failed())
            return 0;
        return type_parameter_rest(*this, mark, first, NameKind::TypeName,
                                   false);
    }
    /* [temp.res]/5: a parameter-declaration of a (non-type)
       template-parameter assumes a qualified-id names a type */
    FlagSet implicit(parameters_implicit_typename, true);
    /* [class.mem]/6: only a function's default argument is a
       complete-class context, not a template-argument's: it ends at '>',
       which the first pass over a member-specification would not stop at */
    FlagSet not_collecting(collecting_members, false);
    FlagSet not_member_default(member_declarator_context, false);
    return parameter_declaration();
}

bool Parser::type_constraint_follows(unsigned ahead, unsigned *length)
{
    return classify_name(ahead, length, false) == NameClass::Concept;
}

NodeIndex Parser::type_constraint()
{
    if (!tokens.files.behavior.has(LanguageFeature::Concepts))
        return beyond_this_step();
    size_t mark = begin_node();
    TokenIndex first = position;
    ScopeIndex scope = 0;
    bool known = false;
    nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!at_identifier())
        return expected("a concept-name", "temp.param");
    add_token();
    if (at(PreprocessingOpOrPunc::Less)) {
        add_token();
        {
            FlagSet greater(greater_is_operator, false);
            if (!at_closing_angle()) {
                template_argument_list();
                if (failed())
                    return 0;
            }
        }
        if (!accept_closing_angle())
            return expected("'>' to end the template-argument-list",
                            "temp.param");
    }
    return finish_node(SyntaxKind::TypeConstraint, mark, first);
}

} // namespace cplusplus

} // extern "C++"
