/*
 * declared-templates.cpp: the semantic side of [temp.pre]: the declaration
 * of a template, its template-head and template-parameters, finding the
 * templates a name denotes, which types depend on template parameters
 * ([temp.dep.type]), template-ids ([temp.names]) and when two template
 * declarations are the same ([temp.over.link]).  Each kind of template has
 * its file: function-template.cpp ([temp.fct]), class-template.cpp
 * ([temp.class]), alias-template.cpp ([temp.alias]), variable-template.cpp,
 * partial-specialization.cpp ([temp.class.spec]), member-definition.cpp
 * ([temp.mem.func]) and deduction-guide.cpp ([temp.deduct.guide]); what
 * they share is declared-templates.h.  Explicit specializations and
 * instantiations are in specializations.cpp, template arguments in
 * template-argument.cpp, deduction in argument-deduction.cpp.  (The grammar
 * is the parser's, in template-declaration.cpp and concept-definition.cpp.)
 *
 * The skeleton of S6b: each declaration answers the subclause whose rules
 * it waits for, by what it declares, so that cxx-sema.py's list of what is
 * unsupported says which kind of template blocks most.  hold_names (called
 * for any declaration that is not well-formed) keeps the names they
 * declare, marked as a template's ([temp.names]).
 */
#include <array>
#include <algorithm>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* a nested-name-specifier's components' kinds into out: i an identifier,
   t a simple-template-id */
static void qualifier_form(SyntaxRef nested, char (&out)[16])
{
    size_t n = 0;
    for (size_t k = 0; k < nested.size() && n < 12; k++) {
        if (nested[static_cast<uint32_t>(k)].is(
                syntax_kind::simple_template_id))
            out[n++] = 't';
        else if (nested[static_cast<uint32_t>(k)].is_identifier())
            out[n++] = 'i';
    }
    out[n] = 0;
}

/* [temp.expl.spec]/5: "Members of an explicitly specialized class
   template are defined in the same manner as members of normal classes, and
   not using the template<> syntax": the explicit specialization that the
   nested-name-specifier of a member template's definition, t, names, or 0.
   A specifier that uses a name of t's template-head names no such class */
entity_index
semantic_analysis::explicit_specialization_nominated(TemplateDeclaration t,
                                                     SyntaxRef nested)
{
    SyntaxRef head = t.template_head();
    if (!head)
        return 0;
    for (token_index i = nested.first_token(); i < nested.end_token(); i++) {
        if (tokens[i].kind != token_kind::identifier)
            continue;
        for (token_index k = head.first_token(); k < head.end_token(); k++)
            if (tokens[k].kind == token_kind::identifier &&
                tokens.identifier(k) == tokens.identifier(i))
                return 0;
    }
    entity_index c = plain_class_nominated(nested);
    if (!c || !is_explicit_specialization(c))
        return 0;
    return c;
}

/*
 * [temp.pre]/1: "A template defines a family of classes, functions, or
 * variables, an alias for a family of types, or a concept."
 */
analysis_result semantic_analysis::template_declaration(TemplateDeclaration t)
{
    /* [temp.concept]/1: "A concept is a template that defines constraints
       on its template arguments." */
    if (auto c = t.concept_definition())
        return concept_definition(t, c);
    return t.declaration().visit(Overloaded{
        /* [temp.fct]/1: "A function template defines an unbounded set of
           related functions." */
        [&](FunctionDefinition f) {
            /* [temp.mem.func]/1: "A member function of a class template
               may be defined outside of the class template definition in
               which it is declared." */
            if (SyntaxRef nested = out_of_class_nested(f))
                if (entity_index c =
                        explicit_specialization_nominated(t, nested))
                    return define_plain_member_template(t, f, c);
            if (out_of_class_member(f) || out_of_class_member_class_function(f))
                return member_definition_of_template(t, f);
            if (SyntaxRef nested = out_of_class_nested(f))
                if (entity_index c = plain_class_nominated(nested))
                    return define_plain_member_template(t, f, c);
            return function_template_definition(t, f);
        },
        /* [temp.mem]/1: "A member template can be defined within or
           outside its class definition or class template definition"
           (template<...> template<...> ...) */
        [&](TemplateDeclaration inner) {
            /* [temp.mem.func]/1's member template of a class template,
               defined outside it */
            SyntaxRef d = inner.declaration();
            if (d.is(syntax_kind::function_definition) &&
                (out_of_class_member(d) ||
                 out_of_class_member_class_function(d)))
                return member_definition_of_template(t, d, inner);
            /* [temp.mem]/1's member class template of a class template,
               defined outside it */
            /* [temp.static]/1's static data member template, defined
               outside the class template */
            if (d.is(syntax_kind::simple_declaration) &&
                out_of_class_variable_member(d))
                return member_definition_of_template(t, d, inner);
            if (d.is(syntax_kind::simple_declaration)) {
                SyntaxRef only = sole_decl_specifier(d);
                if (only && only.is(syntax_kind::class_specifier) &&
                    out_of_class_class_member(only, none_value, true))
                    return member_definition_of_template(t, d, inner);
            }
            /* what the nested template declaration is, for the detail */
            if (d.is(syntax_kind::function_definition)) {
                SyntaxRef nested = out_of_class_nested(d);
                if (!nested)
                    return not_supported_because(
                        t, "temp.mem",
                        "a member template function definition without a "
                        "nested-name-specifier");
                if (nested.size() != 2) {
                    char form[16];
                    qualifier_form(nested, form);
                    std::array<char, 160> why;
                    snprintf(why.data(), sizeof why,
                             "a member template function definition of a "
                             "member class (the nested-name-specifier has "
                             "more than one component: %s)",
                             form);
                    return not_supported_because(t, "temp.mem", why.data());
                }
                return not_supported_because(
                    t, "temp.mem",
                    "a member template function definition whose "
                    "nested-name-specifier is not a simple-template-id");
            }
            if (d.is(syntax_kind::simple_declaration)) {
                /* by form: the qualifier's components (i an identifier, t a
                   simple-template-id) of a class definition or of a
                   variable's declarator-id */
                char form[16] = "";
                const char *kind = "other";
                SyntaxRef only = sole_decl_specifier(d);
                if (only && only.is(syntax_kind::class_specifier)) {
                    kind = "a class definition";
                    auto head = only.class_specifier().class_head();
                    if (head && head.size() == 2 &&
                        head[1].is(syntax_kind::class_head_name) &&
                        head[1].size() == 2 &&
                        head[1][0].is(syntax_kind::nested_name_specifier))
                        qualifier_form(head[1][0], form);
                    else
                        kind = "a class definition without a qualifier";
                } else if (d.size() == 3) {
                    SyntaxElement q = d[1];
                    if (q.is(syntax_kind::init_declarator) && q.size())
                        q = q[0];
                    if (q.is(syntax_kind::qualified_id) && q.size() == 2 &&
                        q[0].is(syntax_kind::nested_name_specifier)) {
                        kind = "a variable";
                        qualifier_form(q[0], form);
                    }
                }
                std::array<char, 160> why;
                snprintf(why.data(), sizeof why,
                         "a member template simple-declaration that is no "
                         "variable or class definition outside its class: %s "
                         "(qualifier %s)",
                         kind, form);
                return not_supported_because(t, "temp.mem", why.data());
            }
            return not_supported_because(t, "temp.mem",
                                         "a member template of another kind of "
                                         "declaration");
        },
        /* [temp.alias]/1: "A template-declaration in which the declaration
           is an alias-declaration declares the identifier to be an alias
           template." */
        [&](AliasDeclaration a) { return alias_template_definition(t, a); },
        [&](SimpleDeclaration s) { return template_simple_declaration(t, s); },
        [&](DeductionGuide g) { return deduction_guide(t, g); },
        /* [temp.expl.spec]/18: "the declaration shall not explicitly
           specialize a class member template if its enclosing class
           templates are not explicitly specialized as well": template<>
           after a template-head that declares parameters specializes a
           member of a template that remains unspecialized */
        [&](ExplicitSpecialization e) {
            SyntaxRef at = e;
            if (e.size() == 4 && !e[3].is_token())
                at = e[3];
            return ill_formed(at,
                              "explicit specialization of a member of a "
                              "template whose enclosing template is not "
                              "explicitly specialized",
                              "temp.expl.spec");
        },
        /* (or no declaration: a token) */
        [&](Declaration) {
            return not_supported_because(
                t, "temp.pre",
                "a template-declaration with no declaration of a handled kind");
        }});
}

/* [temp.mem.class]/1: a member class of a class template defined outside
   it (template<class T> class O<T>::S { ... };): returns the
   simple-template-id O<T> and optionally the member class name token S */
VPRIV SyntaxRef out_of_class_class_member(SyntaxRef only,
                                          optional<token_index &> name,
                                          bool partial)
{
    if (!only || !only.is(syntax_kind::class_specifier))
        return 0;
    auto head = only.class_specifier().class_head();
    if (!head || head.size() < 2 || !head[1].is(syntax_kind::class_head_name) ||
        head[1].size() != 2 ||
        !head[1][0].is(syntax_kind::nested_name_specifier) ||
        !head[1][0][0].is(syntax_kind::simple_template_id))
        return 0;
    /* [temp.class.spec]/6: a member class template of a member class,
       O<T>::C::X<U*>, of its partial specializations only */
    SyntaxElement nested = head[1][0];
    bool member_class = partial && nested.size() == 4 &&
                        nested[2].is_identifier() &&
                        head[1][1].is(syntax_kind::simple_template_id);
    if (nested.size() != 2 && !member_class)
        return {};
    /* ... or a partial specialization's simple-template-id, O<T>::X<U*>
       ([temp.class.spec]/5) */
    if (partial && head[1][1].is(syntax_kind::simple_template_id)) {
        if (name)
            name.value() = head[1][1].first_token();
        return head[1][0][0];
    }
    if (!head[1][1].is_identifier())
        return 0;
    if (name)
        name.value() = head[1][1].token();
    return head[1][0][0];
}

/* [dcl.enum]'s enum-head-name with a nested-name-specifier, the last of
   its parts a simple-template-id */
VPRIV SyntaxRef out_of_class_member_enum(SyntaxRef only,
                                         optional<token_index &> name)
{
    if (!only || !only.is(syntax_kind::enum_specifier) || !only.size())
        return 0;
    SyntaxElement head = only[0];
    if (!head.is(syntax_kind::enum_head))
        head = only;
    for (SyntaxElement part : head.elements()) {
        if (!part.is(syntax_kind::enum_head_name) || part.size() != 2 ||
            !part[0].is(syntax_kind::nested_name_specifier) ||
            !part[1].is_identifier())
            continue;
        SyntaxElement nested = part[0];
        if (nested.size() < 2 ||
            !nested[nested.size() - 2].is(syntax_kind::simple_template_id))
            return 0;
        if (name)
            name.value() = part[1].token();
        return nested;
    }
    return 0;
}

/* a template-declaration whose declaration is a simple-declaration */
analysis_result
semantic_analysis::template_simple_declaration(TemplateDeclaration t,
                                               SimpleDeclaration s)
{
    /* a function template's declaration or a variable template of several
       declarators: which needs the declarator's type */
    if (s.init_declarator_list().is(syntax_kind::init_declarator_list))
        return not_supported_because(
            t, "temp.pre",
            "a templated simple-declaration with several declarators");
    /* [temp.class]/1: "A class template defines the layout and operations
       for an unbounded set of related types." (a declaration with no
       declarator: a class's) */
    SyntaxRef only = sole_decl_specifier(s);
    if (only && only.is(syntax_kind::class_specifier)) {
        if (out_of_class_class_member(only))
            return member_definition_of_template(t, s);
        return class_template_definition(t, only);
    }
    if (out_of_class_member_enum(only, none_value))
        return member_definition_of_template(t, s);
    /* [temp.class]/1's declaration without a definition (template<class T>
       struct S;) */
    if (only && only.is(syntax_kind::elaborated_type_specifier))
        return class_template_declaration(t, only);
    /* [temp.pre]/1: a variable template, its one init-declarator with an
       initializer, after attributes without effect (libc++'s deprecated
       is_pod_v) */
    uint32_t lead = attributes_without_effect_before(s);
    uint32_t gnu_before = leading_gnu_attributes(s);
    if (s.size() == 3 + lead &&
        s.is(s[lead], syntax_kind::decl_specifier_seq) &&
        s.is(s[lead + 1], syntax_kind::init_declarator)) {
        /* (a specialization's template-id after attributes: no rules
           yet) */
        auto item = s[lead + 1];
        if (lead && item.is(item[0], syntax_kind::simple_template_id))
            return not_supported_because(
                t, "temp.pre",
                "an attributed declaration of a variable specialization");
        if (SyntaxRef id = variable_specialization_id(s))
            return variable_partial_specialization(t, s, id, 0);
        /* [dcl.meaning]/1: the same named by a qualified template-id,
           template<class T> constexpr bool N::v<T*> = true; */
        entity_index qualifier = 0;
        if (SyntaxRef id = qualified_variable_specialization_id(s, qualifier))
            return variable_partial_specialization(t, s, id, qualifier);
        /* [temp.static]/1: a static data member of a class template,
           defined outside it */
        if (out_of_class_variable_member(s))
            return member_definition_of_template(t, s);
        return variable_template_definition(t, s);
    }
    /* [temp.class.spec]/1: a partial specialization of a variable
       template declared without an initializer (template<class T> int
       v<T*>;), named plainly or through its namespace */
    if (s.size() == 3 && !lead && s.is(s[0], syntax_kind::decl_specifier_seq)) {
        if (SyntaxRef id = variable_specialization_id(s))
            return variable_partial_specialization(t, s, id, 0);
        entity_index qualifier = 0;
        if (SyntaxRef id = qualified_variable_specialization_id(s, qualifier))
            return variable_partial_specialization(t, s, id, qualifier);
    }
    /* [temp.static]/1: a static data member of a class template defined
       outside it without an initializer (template<class T> int S<T>::m;) */
    if (s.size() == 3 + gnu_before && out_of_class_variable_member(s))
        return member_definition_of_template(t, s);
    /* [temp.fct]/1: a function template's declaration (template<class T>
       T f(T);), one declarator not in an init-declarator-list */
    /* [temp.pre]/1: a variable template without an initializer
       (template<class T> int v;), its one declarator not an
       init-declarator; [basic.def]/2: a definition */
    if (s.size() == 3 + lead && !lead &&
        s.is(s[0], syntax_kind::decl_specifier_seq) && s[1].is_identifier())
        return variable_template_definition(t, s);
    uint32_t gnu = leading_gnu_attributes(s);
    /* a declarator with a trailing-return-type is a function's
       ([dcl.fct]/1; template<class T> auto f() -> T;) */
    /* (and [dcl.decl]/4's trailing requires-clause) */
    uint32_t trailing = static_cast<bool>(trailing_constraint(t));
    if (s.size() == 3 + gnu + trailing &&
        (s.is(s[1 + gnu], syntax_kind::noptr_declarator) ||
         s.is(s[1 + gnu], syntax_kind::ptr_declarator) ||
         s.is(s[1 + gnu], syntax_kind::declarator)))
        return function_template_definition(t, s);
    std::array<char, 160> shape;
    /* (that part may be missing, or a token, which has no kind) */
    const char *part = "none";
    if (1 + gnu < s.size()) {
        if (s[1 + gnu].is_token())
            part = "a token";
        else
            part = syntax_kind_name(s[1 + gnu].kind());
    }
    snprintf(shape.data(), sizeof shape, "%u parts, part 1 is %s", s.size(),
             part);
    return not_supported_because(t, "temp.class", shape.data());
}

/*
 * [temp.pre]/1: the template-head's template-parameter-list: type
 * parameters of the form class identifier (typename identifier), with no
 * default, pack or type-constraint; a requires-clause is [temp.constr].
 * The template is one of namespace scope.
 */
/* [temp.pre]/1: a template-head's requires-clause's constraint-expression,
   or none */
SyntaxElement semantic_analysis::head_constraint(SyntaxRef n) const
{
    if (n.is(syntax_kind::lambda_expression))
        return lambda_constraint(n);
    if (!n.size() || !n[0].is(syntax_kind::template_head))
        return {};
    auto head = n[0];
    for (SyntaxElement c : head.elements()) {
        if (c.is(syntax_kind::requires_clause) && c.size() == 2)
            return c[1];
    }
    return {};
}

/* [dcl.decl]/4: a function template's trailing requires-clause, after the
   declarator of its declaration ([class.mem], [dcl.pre]) or of its
   function-definition ([dcl.fct.def.general]/1), or none */
SyntaxElement semantic_analysis::trailing_constraint(SyntaxRef n) const
{
    if (n.size() != 2 || n[1].is_token())
        return {};
    auto d = n[1];
    if (!d.is(syntax_kind::function_definition, syntax_kind::simple_declaration,
              syntax_kind::member_declaration))
        return {};
    for (SyntaxElement c : d.elements()) {
        if (c.is(syntax_kind::requires_clause) && c.size() == 2)
            return c[1];
    }
    return {};
}

analysis_result semantic_analysis::template_head_parameters(
    SyntaxRef n, owned_array<SyntaxRef> &parameters, bool packs,
    bool constrained, bool pack_anywhere, bool type_constraints)
{
    /* [dcl.fct]/18: an abbreviated function template without a
       template-head, its parameters all invented */
    if (n.is(syntax_kind::function_definition, syntax_kind::simple_declaration,
             syntax_kind::member_declaration)) {
        if (!abbreviated_parameters(n, parameters) || parameters.empty())
            return not_supported_because(
                n, "temp.variadic",
                "a function definition with no template-head or invented "
                "parameters");
        return analysis_result::well_formed;
    }
    if (n.size() != 2 || !n[0].is(syntax_kind::template_head))
        return not_supported_because(n, "temp.pre",
                                     "a template-declaration that is not a "
                                     "template-head and a declaration");
    /* a member alias template of a class of namespace scope
       (member_template_declaration) is the one member template here */
    entity_index top = current_scope;
    while (top && entity_table[top].kind == entity::Kind::class_type)
        top = entity_table[top].enclosing;
    bool member_alias =
        entity_table[current_scope].kind == entity::Kind::class_type &&
        is_namespace(top) && n[1].is(syntax_kind::alias_declaration);
    /* ... and a member class template (member_template_declaration) */
    bool member_class =
        entity_table[current_scope].kind == entity::Kind::class_type &&
        n[1].is(syntax_kind::member_declaration);
    /* ... and a member deduction guide ([temp.deduct.guide]) */
    bool member_guide =
        entity_table[current_scope].kind == entity::Kind::class_type &&
        is_namespace(top) && n[1].is(syntax_kind::deduction_guide);
    /* ... and the template-head of a member variable template's definition
       outside its class (define_template_member), in the scope that binds
       the class's parameters */
    bool member_definition =
        template_member_scope && current_scope == template_member_scope;
    if (!member_alias && !member_class && !member_guide && !member_definition &&
        (!is_namespace(current_scope) || (defining_class && !friend_allowed)))
        return not_supported_because(
            n, "temp.mem", "a member template of this kind or in this scope");
    /* template-head: template < template-parameter-list >; a
       requires-clause is [temp.constr] */
    auto head = n[0];
    if (!template_head_list(head, parameters))
        return not_supported_because(
            n, "temp.pre",
            "a template-head whose parameter list is not allowed");
    /* [dcl.fct]/22: the invented template-parameters after the declared */
    if (!abbreviated_parameters(n, parameters))
        return not_supported_because(n, "temp.variadic",
                                     "unhandled invented parameters of an "
                                     "abbreviated function template");
    if (head_constraint(n) && !constrained)
        return not_supported_because(
            n, "temp.constr", "a requires-clause on this kind of template");
    return validate_template_parameters(n, parameters, packs, pack_anywhere,
                                        type_constraints);
}

/* whether non-type template-parameter p's decl-specifier-seq names anything
   (an identifier before its declared name) */
bool semantic_analysis::names_identifier(SyntaxRef p) const
{
    SyntaxRef specifiers = p;
    if (!p.is(syntax_kind::decl_specifier_seq))
        specifiers = p[0];
    for (token_index t = specifiers.first_token(); t < specifiers.end_token();
         t++)
        if (tokens[t].kind == token_kind::identifier)
            return true;
    return false;
}

analysis_result semantic_analysis::validate_template_parameters(
    SyntaxRef n, const owned_array<SyntaxRef> &parameters, bool packs,
    bool pack_anywhere, bool type_constraints)
{
    /* a type-parameter class identifier_opt, a template template-parameter
       template < type-parameters > class identifier_opt, a
       parameter-declaration decl-specifier-seq identifier_opt, each with =
       and a default template-argument or not: a type-constraint or another
       declarator is a rule of its own */
    for (size_t i = 0; i < parameters.size(); i++) {
        SyntaxRef p = parameters[i];
        template_parameter_parts x;
        if (!template_parameter_form(p, x))
            return not_supported_because(
                p, "temp.param", "a template parameter of an unhandled form");
        /* [temp.param]/4: a type-constraint's immediately-declared
           constraint is one of the template's associated constraints
           ([temp.constr.decl]/3), checked with its requires-clause
           (template_constraints_satisfied): a function template's and a
           partial specialization's ([temp.class.spec.match]/2) */
        if (x.constraint && !type_constraints)
            return not_supported_because(
                p, "temp.param",
                "a type-constraint on this template parameter");
        /* [temp.variadic]/7: a parameter pack of this list named in the
           type-constraint's arguments shall be expanded there (clang:
           "unexpanded parameter pack"): refused, not analysed */
        if (x.constraint) {
            SyntaxRef q = x.constraint;
            for (token_index t = q.first_token(); t < q.end_token(); t++) {
                if (tokens[t].kind != token_kind::identifier)
                    continue;
                bool expanded =
                    t + 1 < q.end_token() &&
                    tokens[t + 1].kind == token_kind::operator_or_punctuator &&
                    tokens[t + 1].op_or_punc ==
                        preprocessing_op_or_punc::ELLIPSIS;
                if (expanded)
                    continue;
                for (size_t k = 0; k < i; k++) {
                    template_parameter_parts earlier;
                    if (template_parameter_form(parameters[k], earlier) &&
                        earlier.pack && earlier.named &&
                        tokens.identifier(earlier.id) == tokens.identifier(t))
                        return not_supported_because(
                            p, "temp.variadic",
                            "a template parameter pack named in a "
                            "type-constraint and not expanded");
                }
            }
        }
        /* [temp.param]/18: "If a template-parameter is a type-parameter
           with an ellipsis prior to its optional identifier ... then the
           template-parameter is a template parameter pack"; /17 a
           parameter-declaration's, int... N: the template's last
           parameter */
        if (x.pack) {
            /* [temp.param]/14: "If a template-parameter of a primary class
               template ... is a template parameter pack, it shall be the
               last template-parameter.  A template parameter pack of a
               function template shall not be followed by another
               template parameter unless that template parameter can be
               deduced": a partial specialization's are all deduced
               ([temp.class.spec]/8.3 aside) */
            if (packs && i + 1 != parameters.size() && !pack_anywhere)
                return ill_formed(p,
                                  "a template parameter pack of a primary "
                                  "class, variable or alias template shall be "
                                  "the last template-parameter",
                                  "temp.param");
            if (!packs || (i + 1 != parameters.size() && !pack_anywhere) ||
                x.has_default)
                return not_supported_because(
                    p, "temp.variadic",
                    "a template parameter pack not allowed in this position or "
                    "form");
            if (!x.template_template)
                continue;
        }
        if (!x.template_template)
            continue;
        /* [temp.param]/1's template-head type-parameter-key: its own
           parameters type-parameters or integral parameter-declarations,
           without defaults; a pack its last */
        owned_array<SyntaxRef> inner;
        if (!template_head_list(x.head, inner) || inner.empty())
            return not_supported_because(p, "temp.arg.template",
                                         "a template template parameter with "
                                         "an unhandled or empty head");
        for (size_t k = 0; k < inner.size(); k++) {
            template_parameter_parts y;
            /* [temp.deduct]/7: a pack's head with a non-type parameter of
               a named type (T::type) is substituted into at deduction,
               also for no elements: not analysed */
            if (x.pack && template_parameter_form(inner[k], y) && !y.type &&
                names_identifier(inner[k]))
                return not_supported_because(
                    p, "temp.arg.template",
                    "a template template parameter pack whose head has a "
                    "non-type parameter of a named type");
            if (!template_parameter_form(inner[k], y) ||
                (y.pack && k + 1 != inner.size()))
                return not_supported_because(
                    p, "temp.arg.template",
                    "a template template parameter with an unhandled inner "
                    "parameter");
        }
    }
    if (parameters.empty())
        return not_supported_because(n, "temp.param",
                                     "an empty template parameter list");
    return analysis_result::well_formed;
}

/*
 * The position among the template's parameters of the type parameter whose
 * type t is (cv-qualified or not), when it is one of the parameters of this
 * template-parameter-list declared before (their entities from
 * template_parameter_entities[first] on, in scope); UINT32_MAX otherwise.
 */
uint32_t semantic_analysis::own_type_parameter_position(qualified_type t,
                                                        entity_index scope,
                                                        uint32_t first) const
{
    const struct type &record = type_table[t.unqualified()];
    if (record.kind != type::Kind::template_parameter)
        return UINT32_MAX;
    entity_index q = record.entity;
    for (size_t k = first; k < template_parameter_entities.size(); k++)
        if (template_parameter_entities[k] == q &&
            entity_table[q].enclosing == scope)
            return static_cast<uint32_t>(entity_table[q].value);
    return UINT32_MAX;
}

/* whether e is a template template-parameter ([temp.param]/1): a template
   of its own parameters whose record is_parameter */
bool semantic_analysis::is_template_template_parameter(entity_index e) const
{
    const entity &named = entity_table[e];
    return named.kind == entity::Kind::template_entity &&
           named.template_record &&
           named.template_record.number() <= function_templates.size() &&
           function_templates[named.template_record].is_parameter &&
           function_templates[named.template_record].entity == e;
}

/* [temp.param]/1's template template-parameter e: a class template of its
   own parameters (in a scope of their own), never defined */
analysis_result semantic_analysis::template_template_record(SyntaxRef n,
                                                            SyntaxRef parameter,
                                                            entity_index e,
                                                            entity_index scope)
{
    template_parameter_parts form;
    template_parameter_form(parameter, form);
    owned_array<SyntaxRef> inner;
    template_head_list(form.head, inner);
    auto own = static_cast<uint32_t>(function_templates.size());
    entity_index inner_scope =
        entity_table.make(entity::Kind::block_scope, 0, scope);
    function_template record;
    record.entity = e;
    record.name = e;
    record.declaration = n;
    record.first_parameter =
        static_cast<uint32_t>(template_parameter_entities.size());
    record.parameter_count = static_cast<uint32_t>(inner.size());
    record.is_class = true;
    record.is_parameter = true;
    VTRY(r, declare_template_parameters(n, inner, inner_scope, own, 0));
    /* [temp.arg.template]/3 matches a placeholder parameter (auto *,
       auto &) by deduction, which template_parameters_match does not do */
    for (uint32_t k = 0; k < record.parameter_count; k++) {
        template_parameter_parts y;
        entity_index inner_parameter =
            template_parameter_entities[record.first_parameter + k];
        if (template_parameter_form(inner[k], y) && y.has_declarator &&
            contains_placeholder(entity_table[inner_parameter].type))
            return not_supported_because(n, "temp.arg.template",
                                         "a template template parameter with "
                                         "a placeholder declarator");
    }
    entity_table[e].template_record = template_ref::at(own);
    function_templates.append(record);
    return analysis_result::well_formed;
}

/*
 * [temp.param]/2: "There is no semantic difference between class and
 * typename in a type-parameter-key."  A type parameter's name is a
 * typedef-name of its template_parameter type; a non-type parameter's
 * (/4: of integral type here) names a value the template's own
 * declarator does not know: an entity of kind none with the parameter's
 * type, which an instantiation binds to a constant.
 */
analysis_result semantic_analysis::declare_template_parameters(
    SyntaxRef n, const owned_array<SyntaxRef> &parameters, entity_index scope,
    uint32_t &index, uint32_t reserved)
{
    owned_array<uint32_t> template_templates;
    auto first = static_cast<uint32_t>(template_parameter_entities.size());
    /* the template's own parameters stay contiguous: their slots are
       reserved first, a template template-parameter's inner parameters
       (declared as it is met, so that a later parameter's type can use
       it) come after them */
    for (size_t i = 0; i < parameters.size(); i++) {
        template_parameter_entities.append(0);
        template_parameter_nodes.append(parameters[i]);
        template_parameter_default_names.append(first);
    }
    for (size_t i = 0; i < parameters.size(); i++) {
        SyntaxRef node = parameters[i];
        template_parameter_parts form;
        if (!template_parameter_form(node, form))
            return not_supported_because(
                node, "temp.param",
                "a template parameter of an unhandled form");
        token_index id = form.id;
        uint32_t name = 0;
        if (form.named)
            name = tokens.identifier(id);
        else if (node.is(syntax_kind::decl_specifier_seq))
            name = invented_parameter_name(node);
        /* [temp.local]/6: "The name of a template-parameter shall not be
           redeclared within its scope (including nested scopes)." */
        if (name && (entity_table.find(scope, name) || name == reserved))
            return ill_formed_at_token(id,
                                       "the name of a template-parameter "
                                       "shall not be redeclared within its "
                                       "scope",
                                       "temp.local");
        entity_index e = 0;
        if (form.template_template) {
            e = entity_table.make(entity::Kind::template_entity, name, scope);
            template_templates.append(static_cast<uint32_t>(i));
            set_template_parameter_entity(first + static_cast<uint32_t>(i), e);
            VTRY(rr, template_template_record(n, node, e, scope));
        } else if (form.type) {
            e = entity_table.make(entity::Kind::typedef_name, name, scope);
            entity_table[e].type = qualified_type::make(
                type_table.of_entity(type::Kind::template_parameter, e),
                cv_none);
        } else {
            /* the parameter's type, in the scope of those before it */
            entity_index saved = current_scope;
            current_scope = scope;
            uint32_t pack_count = 0;
            bool expanded_pack =
                form.pack && expansion_count(node[0].first_token(),
                                             node[0].end_token(), pack_count);
            if (expanded_pack) {
                /* [temp.variadic]/5: a non-type template parameter pack whose
                   type expands an enclosing specialization's pack: validate
                   each element's type; each argument's type is substituted per
                   element in substituted_parameter_type */
                for (uint32_t k = 0; k < pack_count; k++) {
                    expansion_scope exp(*this, true, k);
                    specified sp;
                    placeholder_allowed = true;
                    analysis_result r = decl_specifier_seq(node[0], sp, false);
                    qualified_type type = sp.type;
                    if (r == analysis_result::well_formed &&
                        form.has_declarator) {
                        declarator_meaning dm;
                        flag_set pack(pack_declarator, true);
                        r = declarator(node, form.declarator, type, dm);
                        if (r == analysis_result::well_formed &&
                            (dm.qualifier || dm.qualified_namespace ||
                             !dm.pack != !form.pack || dm.gnu_flags ||
                             dm.aligned || dm.template_id ||
                             dm.has_id != form.named))
                            r = not_supported_because(
                                node, "temp.param",
                                "a non-type template parameter "
                                "with an unhandled declarator");
                    }
                    if (r != analysis_result::well_formed) {
                        current_scope = saved;
                        return r;
                    }
                    if (type_table[type.unqualified()].kind ==
                            type::Kind::fundamental &&
                        type_table[type.unqualified()].fundamental ==
                            fundamental_type::void_) {
                        current_scope = saved;
                        return ill_formed(
                            node,
                            "a non-type template-parameter cannot be "
                            "declared to have type cv void",
                            "temp.param");
                    }
                    if (type_table[type.unqualified()].kind ==
                            type::Kind::class_type &&
                        !made_of_template_parameter(type_table, type) &&
                        tokens.files.behavior.edition <
                            standard_edition::cplusplus_20) {
                        current_scope = saved;
                        return ill_formed(
                            node,
                            "a non-type template-parameter of class type "
                            "requires C++20",
                            "temp.param");
                    }
                }
                current_scope = saved;
                e = entity_table.make(entity::Kind::none, name, scope);
                entity_table[e].type = qualified_type::make(
                    type_table.of_entity(type::Kind::dependent, e), cv_none);
            } else {
                specified sp;
                placeholder_allowed = true;
                analysis_result r = decl_specifier_seq(node[0], sp, false);
                qualified_type type = sp.type;
                if (r == analysis_result::well_formed && form.has_declarator) {
                    declarator_meaning dm;
                    flag_set pack(pack_declarator, true);
                    r = declarator(node, form.declarator, type, dm);
                    if (r == analysis_result::well_formed &&
                        (dm.qualifier || dm.qualified_namespace ||
                         !dm.pack != !form.pack || dm.gnu_flags || dm.aligned ||
                         dm.template_id || dm.has_id != form.named))
                        r = not_supported_because(
                            node, "temp.param",
                            "a non-type template parameter "
                            "with an unhandled declarator");
                }
                current_scope = saved;
                if (r != analysis_result::well_formed)
                    return r;
                /* [dcl.type]/3: a template-parameter's type-specifiers shall
                   not define a class or enumeration */
                if (sp.declares_class || sp.declares_enumeration)
                    for (token_index t = node[0].first_token();
                         t < SyntaxElement(node[0]).end_token(); t++)
                        if (is_operator(tokens[t],
                                        preprocessing_op_or_punc::LEFT_BRACE))
                            return ill_formed(node,
                                              "a type shall not be defined in "
                                              "a template-parameter",
                                              "dcl.type");
                /* [temp.param]/9: "A non-type template-parameter cannot be
                   declared to have type cv void." */
                if (type_table[type.unqualified()].kind ==
                        type::Kind::fundamental &&
                    type_table[type.unqualified()].fundamental ==
                        fundamental_type::void_)
                    return ill_formed(node,
                                      "a non-type template-parameter cannot be "
                                      "declared to have type cv void",
                                      "temp.param");
                /* [temp.param]/6: before C++20 no non-type template-parameter
                   has a class type */
                if (type_table[type.unqualified()].kind ==
                        type::Kind::class_type &&
                    !made_of_template_parameter(type_table, type) &&
                    tokens.files.behavior.edition <
                        standard_edition::cplusplus_20)
                    return ill_formed(node,
                                      "a non-type template-parameter of class "
                                      "type requires C++20",
                                      "temp.param");
                /* [temp.param]/4 with a type that depends on this template's
                   parameters declared before it: template <class T, T v>
                   (libc++'s integral_constant), whose argument gives its
                   type, or typename enable_if<B, int>::type = 0 (libc++'s
                   SFINAE), analysed again with the arguments
                   (template_argument_for) */
                /* [temp.param]/8: "A non-type template-parameter of type
                   'array of T' or 'function type T' is adjusted to be of type
                   'pointer to T'." */
                {
                    const struct type &adjusted =
                        type_table[type.unqualified()];
                    if (adjusted.kind == type::Kind::array)
                        type = qualified_type::make(
                            type_table.pointer_to(adjusted.operand), cv_none);
                    else if (adjusted.kind == type::Kind::function)
                        type = qualified_type::make(type_table.pointer_to(type),
                                                    cv_none);
                }
                /* [temp.dep.constexpr]/2: a parameter type whose array bound is
                   an expression of another parameter (int (*)[sizeof(f(V))]):
                   the arguments' conversions to it are not analysed */
                for (qualified_type walk = type;;) {
                    const struct type &w = type_table[walk.unqualified()];
                    if (w.kind == type::Kind::array && w.entity && w.bound)
                        return not_supported_because(
                            node, "temp.param",
                            "a parameter type with an array bound depending on "
                            "another parameter");
                    if (w.kind != type::Kind::pointer &&
                        w.kind != type::Kind::array &&
                        w.kind != type::Kind::lvalue_reference &&
                        w.kind != type::Kind::rvalue_reference)
                        break;
                    walk = w.operand;
                }
                bool own_parameter_type = own_type_parameter_position(
                                              type, scope, first) != UINT32_MAX;
                bool placeholder = contains_placeholder(type);
                if ((!own_parameter_type && !placeholder &&
                     !made_of_template_parameter(type_table, type) &&
                     !structural_parameter_type(type)) ||
                    sp.typedef_ || sp.static_ || sp.extern_ || sp.constexpr_ ||
                    sp.inline_ || sp.gnu_flags) {
                    analysis_result refused = not_supported(node, "temp.param");
                    const char *why = parameter_refusal_reason(type, sp);
                    last_unsupported_detail(why, strlen(why));
                    return refused;
                }
                e = entity_table.make(entity::Kind::none, name, scope);
                /* /6: "the top-level cv-qualifiers on the template-parameter
                   are ignored when determining its type" */
                entity_table[e].type =
                    qualified_type::make(type.unqualified(), cv_none);
            }
        }
        entity_table[e].value = i;
        entity_table[e].defined = true;
        if (!form.template_template)
            entity_table[e].template_record = template_ref::at(index);
        if (name)
            entity_table.bind(scope, name, e);
        set_template_parameter_entity(first + static_cast<uint32_t>(i), e);
    }
    if (template_templates.empty())
        return analysis_result::well_formed;
    index = static_cast<uint32_t>(function_templates.size());
    for (size_t i = 0; i < parameters.size(); i++) {
        entity_index e = template_parameter_entities[first + i];
        if (entity_table[e].kind != entity::Kind::template_entity)
            entity_table[e].template_record = template_ref::at(index);
    }
    return analysis_result::well_formed;
}

/* the usable function template (member: member function template) whose
   name the held entity is, plus one */
template_ref semantic_analysis::function_template_of(entity_index held,
                                                     bool member) const
{
    if (!held)
        return 0;
    const record_chains &chains = held_templates();
    for (uint32_t i = chains.first(held); i; i = chains.after(i)) {
        const function_template &f =
            function_templates[template_ref::from_number(i)];
        if (!f.unusable && !f.is_class && !f.is_alias && !f.is_variable &&
            is_namespace(entity_table[f.entity].enclosing) != member)
            return template_ref::from_number(i);
    }
    return 0;
}

entity_index semantic_analysis::member_templates_of(entity_index e) const
{
    if (!e)
        return 0;
    if (entity_table[e].kind == entity::Kind::function)
        return entity_table[e].details().member_templates;
    if (entity_table[e].kind == entity::Kind::none &&
        member_function_template_of(e))
        return e;
    return 0;
}

void semantic_analysis::function_template_overloads(
    entity_index held, owned_array<template_ref> &out) const
{
    out.clear();
    if (!held)
        return;
    /* [namespace.def]/7: members of an inline namespace are treated as if they
       were members of the enclosing namespace for lookup and overload sets */
    auto non_inline_ns = [&](entity_index s) {
        while (s && entity_table[s].kind == entity::Kind::namespace_entity &&
               entity_table[s].inline_)
            s = entity_table[s].enclosing;
        return s;
    };
    bool in_ns = is_namespace(entity_table[held].enclosing);
    entity_index base_ns = 0;
    uint32_t held_id = entity_table[held].name;
    if (in_ns)
        base_ns = non_inline_ns(entity_table[held].enclosing);
    auto usable = [&](uint32_t i) {
        const function_template &f =
            function_templates[template_ref::from_number(i)];
        return !f.unusable && !f.is_class && !f.is_alias && !f.is_variable;
    };
    /* the templates the held entity, or one it shadows, holds */
    const record_chains &chains = held_templates();
    for (entity_index h = held; h;
         h = entity_table[h].details().using_shadow_of)
        for (uint32_t i = chains.first(h); i; i = chains.after(i))
            if (usable(i))
                out.append(template_ref::from_number(i));
    /* and the namespace's of that name, over its inline namespaces */
    if (in_ns) {
        templates_by_identifier.update(function_templates,
                                       [&](const function_template &t) {
                                           return entity_table[t.name].name;
                                       });
        for (uint32_t i = templates_by_identifier.first(held_id); i;
             i = templates_by_identifier.after(i)) {
            entity_index fn =
                function_templates[template_ref::from_number(i)].name;
            if (usable(i) && fn && is_namespace(entity_table[fn].enclosing) &&
                non_inline_ns(entity_table[fn].enclosing) == base_ns)
                out.append(template_ref::from_number(i));
        }
    }
    /* in declaration order, each once */
    if (out.size() < 2)
        return;
    std::sort(
        out.begin(), out.begin() + out.size(),
        [](template_ref l, template_ref r) { return l.number() < r.number(); });
    size_t kept = 0;
    for (size_t i = 0; i < out.size(); i++)
        if (!kept || out[kept - 1] != out[i])
            out[kept++] = out[i];
    out.resize(kept);
}

void semantic_analysis::inline_set_functions(
    entity_index held, owned_array<entity_index> &out) const
{
    if (!held)
        return;
    auto add = [&](entity_index f) {
        for (entity_index g : out)
            if (g == f)
                return;
        out.append(f);
    };
    auto add_held = [&](entity_index h) {
        for (const template_name_function &x : template_name_functions)
            if (x.name == h)
                add(x.function);
    };
    add_held(held);
    entity_index scope = entity_table[held].enclosing;
    if (!is_namespace(scope))
        return;
    /* [namespace.def]/7: "Members of an inline namespace can be used in
       most respects as though they were members of the enclosing
       namespace": the namespace that is no inline one, then its inline
       namespaces and theirs (as function_template_overloads takes their
       templates) */
    while (scope &&
           entity_table[scope].kind == entity::Kind::namespace_entity &&
           entity_table[scope].inline_)
        scope = entity_table[scope].enclosing;
    owned_array<entity_index> set;
    set.append(scope);
    for (size_t i = 0; i < set.size(); i++) {
        if (!entity_table[set[i]].has_using_directive)
            continue;
        for (const using_directive_record &u : using_directives) {
            const entity &nominated = entity_table[u.nominated];
            if (u.scope != set[i] || !nominated.inline_ ||
                nominated.enclosing != set[i])
                continue;
            bool seen = false;
            for (entity_index other : set)
                if (other == u.nominated)
                    seen = true;
            if (!seen)
                set.append(u.nominated);
        }
    }
    uint32_t name = entity_table[held].name;
    for (entity_index s : set) {
        entity_index e = entity_table.find(s, name);
        if (!e || e == held)
            continue;
        if (entity_table[e].kind == entity::Kind::function) {
            owned_array<entity_index> chain;
            overload_set(e, chain);
            for (entity_index f : chain)
                add(f);
        } else if (entity_table[e].kind == entity::Kind::none)
            add_held(e);
    }
}

template_ref semantic_analysis::class_template_of(entity_index e) const
{
    if (!e)
        return 0;
    /* [temp.local]/1: "the injected-class-name can be used as a
       template-name or a type-name.  When it is used with a
       template-argument-list ... it refers to the specified class template
       specialization" */
    if (entity_table[e].kind == entity::Kind::class_type &&
        entity_table[e].instantiation)
        return entity_table[specialized_template(e)].template_record;
    return template_of_form(e, &function_template::is_class);
}

bool semantic_analysis::is_type_template(entity_index e) const
{
    if (class_template_of(e) || alias_template_of(e))
        return true;
    /* (the template's own entity, which a declaration and a use bind) */
    const entity &x = entity_table[e];
    if (x.kind != entity::Kind::template_entity || !x.template_record)
        return false;
    const function_template &record = function_templates[x.template_record];
    return (record.is_class || record.is_alias) && !record.unusable;
}

template_ref semantic_analysis::alias_template_of(entity_index e) const
{
    return template_of_form(e, &function_template::is_alias);
}

/* the usable template of the form (is_class, is_alias, is_variable) whose
   name the held entity e is, plus one */
template_ref
semantic_analysis::template_of_form(entity_index e,
                                    bool function_template::*form) const
{
    if (!e)
        return 0;
    const record_chains &chains = held_templates();
    for (uint32_t i = chains.first(e); i; i = chains.after(i))
        if (function_templates[template_ref::from_number(i)].*form &&
            !function_templates[template_ref::from_number(i)].unusable)
            return template_ref::from_number(i);
    return 0;
}

/* the simple-template-id id's template-name, an identifier, looked up
   unqualified or in the qualifier's scope (x), the entity it names or holds (named); false for another
   form */
bool semantic_analysis::template_id_name(SyntaxRef id, lookup_result &x,
                                         entity_index &named,
                                         entity_index qualifier) const
{
    SyntaxElement template_name = id.simple_template_id().template_name();
    if (!template_name)
        return false;
    uint32_t name = tokens.identifier(template_name.token());
    /* [basic.lookup.qual]: after a nested-name-specifier, in the scope it
       nominates */
    if (qualifier)
        x = lookup_qualified(qualifier, name, lookup_filter::any);
    else
        x = lookup_unqualified(name, lookup_filter::any);
    named = x.entity;
    if (!named)
        named = x.unknown_entity;
    return true;
}

/* the dependent type template t's simple-template-id with arguments
   denotes ([temp.dep.type]/9), not instantiated; one per template and
   arguments */
type_index semantic_analysis::dependent_specialization(
    entity_index t, const owned_array<template_argument> &arguments)
{
    if (uint32_t k = find_instantiation(
            t, arguments.data(), static_cast<uint32_t>(arguments.size())))
        return entity_table[instantiations[instantiation_ref::from_number(k)]
                                .specialization]
            .type.unqualified();
    instantiation_record record;
    record.template_entity = t;
    record.first_argument = static_cast<uint32_t>(template_arguments.size());
    record.argument_count = static_cast<uint32_t>(arguments.size());
    for (const template_argument &a : arguments)
        template_arguments.append(a);
    auto index = static_cast<uint32_t>(instantiations.size());
    entity_index e =
        entity_table.make(entity::Kind::template_specialization,
                          entity_table[t].name, entity_table[t].enclosing);
    entity_table[e].type = qualified_type::make(
        type_table.of_entity(type::Kind::dependent, e), cv_none);
    entity_table[e].instantiation = instantiation_ref::at(index);
    entity_table[e].linkage_of_name = entity_table[t].linkage_of_name;
    record.specialization = e;
    instantiations.append(record);
    return entity_table[e].type.unqualified();
}

/* whether a type is made of a template-parameter type, of one at
   position from or after if from is given */
VPRIV bool made_of_template_parameter(const types &table, qualified_type t,
                                      optional<const entities &> parameters,
                                      uint64_t from)
{
    const struct type &r = table[t.unqualified()];
    switch (r.kind) {
    case type::Kind::template_parameter:
        return !parameters || parameters.value()[r.entity].value >= from;
    case type::Kind::dependent:
        /* typename Q::name depends on what Q does */
        if (parameters &&
            parameters.value()[r.entity].kind == entity::Kind::dependent_member)
            return made_of_template_parameter(
                table,
                qualified_type::make(
                    type_index_in(parameters.value()[r.entity].value), cv_none),
                parameters, from);
        return true;
    case type::Kind::bit_int:
        return r.entity &&
               (!parameters || parameters.value()[r.entity].value >= from);
    case type::Kind::vector:
        return made_of_template_parameter(table, r.operand, parameters, from);
    case type::Kind::ext_vector:
        if (r.entity &&
            (!parameters || parameters.value()[r.entity].value >= from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case type::Kind::array:
        /* T[N]: N a non-type template-parameter */
        if (r.entity &&
            (!parameters || parameters.value()[r.entity].value >= from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case type::Kind::pointer_to_member:
        /* [temp.dep.type]/9: a pointer to member of a dependent class, or
           to a dependent member type */
        if (!r.entity &&
            made_of_template_parameter(
                table, qualified_type::make(type_index_in(r.bound), cv_none),
                parameters, from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case type::Kind::pointer:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::pack_expansion:
    case type::Kind::atomic:
    case type::Kind::complex:
    case type::Kind::block_pointer:
        return made_of_template_parameter(table, r.operand, parameters, from);
    case type::Kind::function: {
        if (made_of_template_parameter(table, r.operand, parameters, from))
            return true;
        checked_span<const qualified_type> p =
            table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++)
            if (!parameter_repeats(p, i) &&
                made_of_template_parameter(table, p[i], parameters, from))
                return true;
        return false;
    }
    default:
        return false;
    }
}

bool semantic_analysis::depends_on_template_parameter(qualified_type t) const
{
    return made_of_template_parameter(type_table, t);
}

/* whether template argument a is simply the template parameter pe (or its
   unexpanded pack pe...) */
bool semantic_analysis::argument_is_parameter(const template_argument &a,
                                              entity_index pe) const
{
    return a.template_entity == pe ||
           (a.kind == template_argument::kind_t::type && !a.template_entity &&
            a.type == entity_table[pe].type) ||
           (a.kind == template_argument::kind_t::pack && a.count == 1 &&
            pack_arguments[a.value].count == UINT32_MAX &&
            pack_arguments[a.value].template_entity == pe);
}

/* whether a template argument, or a pack's element, is dependent */
bool semantic_analysis::dependent_arguments(
    const owned_array<template_argument> &arguments) const
{
    for (const template_argument &a : arguments) {
        if (depends_on_template_parameter(a.type) || a.template_entity)
            return true;
        if (a.kind == template_argument::kind_t::pack) {
            if (a.count == UINT32_MAX)
                return true;
            for (uint32_t k = 0; k < a.count; k++)
                if (depends_on_template_parameter(
                        pack_arguments[a.value + k].type) ||
                    pack_arguments[a.value + k].template_entity ||
                    pack_arguments[a.value + k].count == UINT32_MAX)
                    return true;
        }
    }
    return false;
}

/* the scope of the template-parameters ([basic.scope.temp]) in outer, the
   parameters declared in it (declare_template_parameters, reserved the
   template's name), the template's record index-to-be and its first
   parameter */
analysis_result semantic_analysis::template_parameter_scope(
    SyntaxRef n, const owned_array<SyntaxRef> &parameters, entity_index outer,
    uint32_t reserved, uint32_t &index, entity_index &scope, uint32_t &first)
{
    index = static_cast<uint32_t>(function_templates.size());
    scope = entity_table.make(entity::Kind::block_scope, 0, outer);
    entity_table[scope].template_scope = true;
    first = static_cast<uint32_t>(template_parameter_entities.size());
    return declare_template_parameters(n, parameters, scope, index, reserved);
}

/* whether a template-parameter without a default follows one with a
   default ([temp.param]/14: "each subsequent template-parameter shall
   either have a default template-argument supplied or be a template
   parameter pack"; LLVM's all_types_equal<T = void, Ts...>) */
bool semantic_analysis::default_missing_after_one(
    const owned_array<SyntaxRef> &parameters) const
{
    bool defaulted = false;
    for (SyntaxRef p : parameters) {
        template_parameter_parts x;
        bool pack = template_parameter_form(p, x) && x.pack;
        if (template_parameter_has_default(p))
            defaulted = true;
        else if (defaulted && !pack)
            return true;
    }
    return false;
}

/* template_id_arguments with the template-parameters of scope in scope;
   what they record for claims is dropped */
analysis_result semantic_analysis::template_id_arguments_in(
    SyntaxRef id, template_ref ct, entity_index scope,
    owned_array<template_argument> &arguments)
{
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    entity_index saved_scope = current_scope;
    current_scope = scope;
    analysis_result r = template_id_arguments(id, ct, arguments);
    current_scope = saved_scope;
    expressions.resize(expressions_before);
    drop_uses(uses_before);
    return r;
}

/* the items of a comma-separated list (written), each marked whether an
   ellipsis follows it (expansion, [temp.variadic]/5); false for an
   ellipsis that follows none or another */
bool semantic_analysis::expansion_list(SyntaxRef list,
                                       owned_array<SyntaxElement> &written,
                                       owned_array<bool> &expansion) const
{
    for (SyntaxElement a : list.elements()) {
        if (a.is(preprocessing_op_or_punc::COMMA))
            continue;
        if (a.is(preprocessing_op_or_punc::ELLIPSIS)) {
            if (written.empty() || expansion.back())
                return false;
            expansion.back() = true;
            continue;
        }
        written.append(a);
        expansion.append(false);
    }
    return true;
}

/* a declaration's decl-specifier-seq when it is all the declaration has
   (no declarator) and one decl-specifier, a node: that decl-specifier;
   else 0 */
SyntaxRef semantic_analysis::sole_decl_specifier(SyntaxRef declaration) const
{
    if (declaration.size() != 2 ||
        !declaration[0].is(syntax_kind::decl_specifier_seq))
        return 0;
    auto seq = declaration[0];
    if (seq.size() != 1 || seq[0].is_token())
        return 0;
    return seq[0];
}

bool semantic_analysis::depends_on_parameter_from(qualified_type t,
                                                  uint64_t from) const
{
    /* a dependent alias template-id (void_t<typename U::type>, kept by
       alias_template_specialization): it depends on what its arguments
       do, the template-parameters at from or after */
    qualified_type inner = t;
    while (type_table[inner.unqualified()].kind == type::Kind::pointer ||
           type_table[inner.unqualified()].kind ==
               type::Kind::lvalue_reference ||
           type_table[inner.unqualified()].kind == type::Kind::rvalue_reference)
        inner = type_table[inner.unqualified()].operand;
    const struct type &r = type_table[inner.unqualified()];
    /* (a function type's, as std::function<Node<T>()>'s argument: each of
       its types so, [temp.arg.explicit]/7) */
    if (r.kind == type::Kind::function) {
        if (depends_on_parameter_from(r.operand, from))
            return true;
        checked_span<const qualified_type> p =
            type_table.parameters(inner.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++)
            if (depends_on_parameter_from(p[i], from))
                return true;
        return false;
    }
    if (r.kind == type::Kind::dependent && r.entity &&
        entity_table[r.entity].kind == entity::Kind::template_specialization &&
        entity_table[r.entity].instantiation) {
        const instantiation_record &x =
            instantiations[entity_table[r.entity].instantiation];
        /* [temp.deduct.type]/8's TT<int>: the template-name TT is a
           template-parameter that participates in deduction, whatever
           its arguments are */
        if (template_template_parameter(x.template_entity) &&
            entity_table[x.template_entity].value >= from)
            return true;
        auto depends_on = [&](const template_argument &a) {
            if (a.kind == template_argument::kind_t::type)
                return depends_on_parameter_from(a.type, from);
            if (a.kind == template_argument::kind_t::pack)
                return true;
            /* a template-parameter named (its position value), else a
               constant (SkSpan<T>'s defaulted extent) */
            /* (a dependent expression, of no position: a defaulted
               argument's, TArray<T>'s bool, which the arguments it names
               stand for) */
            if (a.template_entity && a.value == UINT32_MAX)
                return false;
            if (a.template_entity)
                return a.value >= from;
            return a.kind != template_argument::kind_t::value ||
                   made_of_template_parameter(type_table, a.type, entity_table,
                                              from);
        };
        for (uint32_t i = 0; i < x.argument_count; i++) {
            const template_argument &a =
                template_arguments[x.first_argument + i];
            if (a.kind != template_argument::kind_t::pack) {
                if (depends_on(a))
                    return true;
                continue;
            }
            /* (a pack's elements: void_t's) */
            for (uint32_t k = 0; k < a.count; k++)
                if (depends_on(pack_arguments[a.value + k]))
                    return true;
        }
        return false;
    }
    return made_of_template_parameter(type_table, t, entity_table, from);
}

bool semantic_analysis::pack_pattern_deduces(entity_index e) const
{
    if (entity_table[e].kind != entity::Kind::dependent_written)
        return false;
    SyntaxRef pattern(node_index(static_cast<uint32_t>(entity_table[e].value)));
    if (!pattern.is(syntax_kind::type_id))
        return false;
    /* [temp.deduct.type]/5.1, /5.2: an expansion of typename X<T>::type,
       decltype(...), or an alias template that uses one
       (std::type_identity_t<Args>...), deduces nothing */
    token_index first = pattern.first_token();
    if (SyntaxElement::from_token(first).is(standard_keyword::typename_) ||
        SyntaxElement::from_token(first).is(standard_keyword::decltype_))
        return false;
    if (tokens[first].kind == token_kind::identifier) {
        uint32_t id = tokens.identifier(first);
        for (size_t i = 0; i < function_templates.size(); i++) {
            const function_template &f = function_templates.at_index(i);
            if (!f.is_alias || f.unusable || !f.definition ||
                entity_table[f.name].name != id)
                continue;
            for (token_index t = f.definition.first_token();
                 t < f.definition.end_token(); t++)
                if (SyntaxElement::from_token(t).is(
                        standard_keyword::typename_) ||
                    SyntaxElement::from_token(t).is(
                        standard_keyword::decltype_))
                    return false;
        }
    }
    return true;
}

bool semantic_analysis::argument_deduces_parameter_from(
    const template_argument &a, uint64_t from) const
{
    if (a.kind == template_argument::kind_t::type)
        return deduces_parameter_from(a.type, from);
    if (a.kind == template_argument::kind_t::pack) {
        if (a.count != UINT32_MAX) {
            for (uint32_t k = 0; k + 1 < a.count; k++) {
                const template_argument &e = pack_arguments[a.value + k];
                if (e.kind == template_argument::kind_t::pack &&
                    e.count == UINT32_MAX)
                    return false;
            }
            for (uint32_t k = 0; k < a.count; k++)
                if (argument_deduces_parameter_from(pack_arguments[a.value + k],
                                                    from))
                    return true;
            return false;
        }
        if (!a.template_entity)
            return false;
        entity::Kind written = entity_table[a.template_entity].kind;
        if (written == entity::Kind::dependent_written)
            return pack_pattern_deduces(a.template_entity);
        if (written == entity::Kind::dependent_value)
            return false;
        return entity_table[a.template_entity].value >= from;
    }
    if (!a.template_entity)
        return false;
    entity::Kind kind = entity_table[a.template_entity].kind;
    /* [temp.deduct.type]/5.3: a non-type template argument in which a
       subexpression references a template parameter is a non-deduced context */
    if (kind == entity::Kind::dependent_value ||
        kind == entity::Kind::dependent_written)
        return false;
    if (a.value >= from)
        return true;
    return a.kind == template_argument::kind_t::value && a.type.unqualified() &&
           deduces_parameter_from(a.type, from);
}

bool semantic_analysis::deduces_parameter_from(qualified_type t,
                                               uint64_t from) const
{
    const struct type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case type::Kind::template_parameter:
        return entity_table[r.entity].value >= from;
    case type::Kind::pointer:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::pack_expansion:
    case type::Kind::atomic:
    case type::Kind::complex:
    case type::Kind::block_pointer:
    case type::Kind::vector:
        return deduces_parameter_from(r.operand, from);
    case type::Kind::ext_vector:
        if (r.entity && entity_table[r.entity].value >= from)
            return true;
        return deduces_parameter_from(r.operand, from);
    case type::Kind::bit_int:
        return r.entity && entity_table[r.entity].value >= from;
    case type::Kind::array:
        /* [temp.deduct.type]/5.3: an array bound that is an expression
           naming a template parameter (r.bound != 0) is a non-deduced context;
           only a bound naming a non-type template parameter ([temp.deduct.type]/8's
           T[i]) participates in deduction */
        if (r.entity && !r.bound && entity_table[r.entity].value >= from)
            return true;
        return deduces_parameter_from(r.operand, from);
    case type::Kind::pointer_to_member:
        if (!r.entity &&
            deduces_parameter_from(
                qualified_type::make(type_index_in(r.bound), cv_none), from))
            return true;
        return deduces_parameter_from(r.operand, from);
    case type::Kind::function: {
        if (deduces_parameter_from(r.operand, from))
            return true;
        checked_span<const qualified_type> p =
            type_table.parameters(t.unqualified());
        /* [temp.deduct.type]/5.7: a function parameter pack that does not
           occur at the end of the parameter-declaration-list is non-deduced */
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            if (i + 1 < r.parameter_count &&
                type_table[p[i].unqualified()].kind ==
                    type::Kind::pack_expansion)
                continue;
            if (deduces_parameter_from(p[i], from))
                return true;
        }
        return false;
    }
    case type::Kind::dependent: {
        /* [temp.deduct.type]/5.1, /5.2: a dependent member
           (typename Q::type), a type transformation (__remove_const(T)), or a
           dependent written type (decltype(...)) is a non-deduced context */
        if (!r.entity ||
            entity_table[r.entity].kind !=
                entity::Kind::template_specialization ||
            !entity_table[r.entity].instantiation)
            return false;
        const instantiation_record &x =
            instantiations[entity_table[r.entity].instantiation];
        /* [temp.deduct.type]/8's TT<T>: the template template-parameter TT
           participates in deduction regardless of its arguments */
        if (template_template_parameter(x.template_entity) &&
            entity_table[x.template_entity].value >= from)
            return true;
        /* [temp.alias]/2, [temp.deduct.type]/5.1: an unexpanded alias
           template whose body uses typename or decltype is non-deduced */
        if (template_ref alias = template_record(x.template_entity)) {
            const function_template &f = function_templates[alias];
            if (f.is_alias && f.definition) {
                for (token_index tok = f.definition.first_token();
                     tok < f.definition.end_token(); tok++)
                    if (SyntaxElement::from_token(tok).is(
                            standard_keyword::typename_) ||
                        SyntaxElement::from_token(tok).is(
                            standard_keyword::decltype_))
                        return false;
            }
        }
        /* [temp.deduct.type]/9: if a pack expansion is not the last template
           argument, the entire template argument list is non-deduced */
        for (uint32_t i = 0; i + 1 < x.argument_count; i++) {
            const template_argument &a =
                template_arguments[x.first_argument + i];
            if (a.kind == template_argument::kind_t::pack &&
                a.count == UINT32_MAX)
                return false;
        }
        for (uint32_t i = 0; i < x.argument_count; i++)
            if (argument_deduces_parameter_from(
                    template_arguments[x.first_argument + i], from))
                return true;
        return false;
    }
    default:
        return false;
    }
}

/*
 * [temp.names]/1 with [temp.arg.type]/1: template-name <
 * template-argument-list > naming a class template, its arguments type-ids;
 * the specialization instantiated ([temp.inst]/2), its type the type.
 */
analysis_result semantic_analysis::template_type(SyntaxRef id,
                                                 entity_index scope,
                                                 bool qualified,
                                                 type_index &type,
                                                 optional<Qualifiers &> cv)
{
    SyntaxElement template_name = id.simple_template_id().template_name();
    if (!template_name)
        return not_supported_because(id, "temp.names",
                                     "a template-id with no template-name");
    uint32_t name = tokens.identifier(template_name.token());
    lookup_result x;
    if (qualified)
        x = lookup_qualified(scope, name, lookup_filter::any);
    else
        x = lookup_unqualified(name, lookup_filter::any);
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (qualified && !in_destructor_name && named && scope &&
        !is_namespace(scope) &&
        entity_table[scope].kind == entity::Kind::class_type &&
        entity_table[scope].name == name &&
        entity_table[named].kind == entity::Kind::class_type &&
        entity_table[named].name == name)
        /* [class.qual]/2: the injected-class-name of the nominated class C
           after C:: "is instead considered to name the constructor of class
           C", which is not a template-name: [impl.clang] clang's "qualified
           reference to 'X' is a constructor name rather than a template
           name" */
        return ill_formed_at_token(template_name.token(),
                                   "a constructor name is not a template "
                                   "name: C::C names the constructor of C",
                                   "class.qual");
    if (!named && qualified && !x.unknown) {
        VTRY(m, missing_member(template_name.token(), scope));
    }
    /* [class.access]/4: a member template named by a qualified template-id
       (A<short>::C::B<int*>) is access-checked like any member's name */
    if (qualified && named && scope && !is_namespace(scope) &&
        entity_table[scope].kind == entity::Kind::class_type &&
        entity_table[named].enclosing &&
        entity_table[entity_table[named].enclosing].kind ==
            entity::Kind::class_type &&
        !accessible(named, scope))
        return ill_formed_at_token(template_name.token(),
                                   "a private or protected member's name can "
                                   "be used only by members and friends of "
                                   "the class in which it is declared",
                                   "class.access");
    if (!named && !qualified && is_builtin_common_type(name))
        return builtin_common_type(id, type);
    if (!named && !qualified && is_builtin_dedup_pack(name))
        /* (a pack expansion's pattern is taken where it is expanded) */
        return not_supported_because(
            id, "ext.clang",
            "__builtin_dedup_pack not expanded in a template argument list or "
            "a base-specifier list");
    if (!named && !qualified && is_builtin_type_pack_element(name))
        return builtin_type_pack_element(id, type, cv);
    if (!named && !qualified && is_builtin_make_integer_seq(name))
        return builtin_make_integer_seq(id, type);
    template_ref ct = class_template_of(named);
    if (!ct) {
        template_ref at = alias_template_of(named);
        if (at) {
            used(template_name.token(), function_templates[at].entity);
            return alias_template_type(id, at, type, cv);
        }
        analysis_result refused = not_supported(id, "temp.names");
        template_name_detail(template_name.token(), x, named);
        return refused;
    }
    used(template_name.token(), function_templates[ct].entity);
    owned_array<template_argument> arguments;
    VTRY(filled, template_id_arguments(id, ct, arguments));
    /* [temp.dep.type]/9: "the template name is a template parameter" */
    bool dependent =
        function_templates[ct].is_parameter || dependent_arguments(arguments);
    if (dependent) {
        /* [temp.dep.type]/9: "A type is dependent if it is ... a
           simple-template-id in which either the template name is a
           template parameter or any of the template arguments is a
           dependent type": a template's own declarator names it (not
           instantiated); one per template and arguments */
        type =
            dependent_specialization(function_templates[ct].entity, arguments);
        return analysis_result::well_formed;
    }
    /* [temp.names]/8: "When the template-name of a simple-template-id
       names a constrained non-function template ... the constraints of
       that template shall be satisfied" ([temp.constr.decl]/3: its
       requires-clause) */
    if (template_head_constrained(function_templates[ct].declaration)) {
        bool satisfied = true;
        VTRY(s, template_constraints_satisfied(ct, arguments, satisfied));
        if (!satisfied && substituting)
            return analysis_result::ill_formed;
        if (!satisfied)
            return ill_formed(id,
                              "the template's constraints are not satisfied",
                              "temp.names");
    }
    entity_index c = 0;
    VTRY(r, instantiate_class(id, ct, &arguments[0],
                              static_cast<uint32_t>(arguments.size()), c,
                              !(qualified && explicit_instantiating)));
    type = entity_table[c].type.unqualified();
    return analysis_result::well_formed;
}

/* the record (index plus one) of the template template-parameter whose
   argument the unqualified template-name of the simple-template-id id
   names now, when it has default template-arguments of its own
   ([temp.param]/17); else 0 */
template_ref semantic_analysis::bound_template_template_of(SyntaxRef id) const
{
    SyntaxElement first = id[0];
    while (!first.is_token() && first.size() == 1)
        first = first[0];
    if (!first.is_token() ||
        tokens[first.token()].kind != token_kind::identifier)
        return 0;
    uint32_t name = tokens.identifier(first.token());
    bound_templates_by_name.update(
        bound_template_templates,
        [](const bound_template_template &b) { return b.name; });
    if (!bound_templates_by_name.first(name))
        return 0;
    lookup_result x = lookup_unqualified(name, lookup_filter::any);
    entity_index named = x.entity;
    if (!named)
        named = x.unknown_entity;
    if (!named)
        return 0;
    /* the latest of them whose parameter has defaults and is declared by
       the template id is written in (several templates' parameters of one
       name may be bound to one argument; the definition of a member
       outside its template redeclares the parameter without the defaults,
       [temp.param]/17) */
    uint32_t found = 0;
    for (uint32_t i = bound_templates_by_name.first(name); i;
         i = bound_templates_by_name.after(i)) {
        const bound_template_template &b = bound_template_templates[i - 1];
        if (b.target != named)
            continue;
        uint32_t record = entity_table[b.parameter].template_record.number();
        if (!record)
            continue;
        const function_template &formal =
            function_templates[template_ref::from_number(record)];
        if (id.first_token() < formal.declaration.first_token() ||
            id.first_token() >= formal.declaration.end_token())
            continue;
        for (uint32_t k = 0; k < formal.parameter_count; k++) {
            template_parameter_parts form;
            if (template_parameter_form(
                    template_parameter_nodes[formal.first_parameter + k],
                    form) &&
                form.has_default)
                found = record;
        }
    }
    return template_ref::from_number(found);
}

/* a pack's element of unknown count: the pattern of a pack expansion as
   its dependent written type */
semantic_analysis::template_argument
semantic_analysis::dependent_pack_element(SyntaxElement pattern)
{
    template_argument v;
    v.kind = template_argument::kind_t::pack;
    v.type = qualified_type::make(dependent_written_type(pattern), cv_none);
    v.template_entity = type_table[v.type.unqualified()].entity;
    v.value = UINT32_MAX;
    v.count = UINT32_MAX;
    return v;
}

/*
 * [temp.names]/1: a simple-template-id's template-arguments for the class
 * template function_templates[ct], in order, then [temp.arg]/4's
 * defaults for those not given.
 */
analysis_result semantic_analysis::template_id_arguments(
    SyntaxRef id, template_ref ct, owned_array<template_argument> &arguments)
{
    /* [temp.class.spec]/8: the checks of a specialized argument apply to
       the list partial_arguments was raised for, not to a template-id in
       one of its arguments */
    scoped_value taken(partial_arguments_taken);
    scoped_value specialized(specialized_arguments,
                             partial_arguments > partial_arguments_taken);
    partial_arguments_taken = partial_arguments;
    return template_id_arguments_scoped(id, ct, arguments);
}

analysis_result semantic_analysis::template_id_arguments_scoped(
    SyntaxRef id, template_ref ct, owned_array<template_argument> &arguments)
{
    /* (taken by this template-id alone, not the ones in its arguments) */
    owned_array<bool> *failed = failed_arguments;
    failed_arguments = nullptr;
    bool any_failed = false;
    /* [temp.param]/17: a template-id naming the argument of a template
       template-parameter that has defaults takes them */
    template_ref formal = bound_template_template_of(id);
    if (formal && function_templates[formal].parameter_count ==
                      function_templates[ct].parameter_count)
        ct = formal;
    const function_template ft = function_templates[ct];
    uint32_t count = ft.parameter_count;
    /* [temp.inst]/2: a specialization named in a template-argument-list
       (And<B, E<U...>>::value in a nested-name-specifier, or
       conditional_t<B, E<T>, F> in a base-clause) is only named; a
       nested-name-specifier inside an argument raises require_complete_class
       for its own class */
    nested_template_id = false;
    scoped_value<uint32_t> complete(require_complete_class, 0);
    /* [temp.arg]/1: "When the parameter declared by the template is a
       template parameter pack, it will correspond to zero or more
       template-arguments": the last parameter's, the arguments from its
       position on */
    uint32_t pack = count;
    if (count && template_parameter_is_pack(ft.first_parameter + count - 1))
        pack = count - 1;
    owned_array<template_argument> elements;
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    uint32_t arg_start = 2;
    if (id.size() > 2 && id[0].is(syntax_kind::nested_name_specifier))
        arg_start = 3;
    for (uint32_t i = arg_start; i + 1 < id.size(); i++) {
        if (id[i].is(preprocessing_op_or_punc::ELLIPSIS)) {
            if (written.empty() || expansion.back())
                return not_supported_because(
                    id, "temp.variadic",
                    "a misplaced ellipsis in a template argument list");
            expansion.back() = true;
            continue;
        }
        if (id[i].is(syntax_kind::template_argument_list)) {
            if (!expansion_list(id[i], written, expansion))
                return not_supported_because(id, "temp.variadic",
                                             "a template argument list whose "
                                             "expansions cannot be listed");
        } else {
            written.append(id[i]);
            expansion.append(false);
        }
    }
    /* a type-id that ends in the ellipsis: its pattern the type-id before
       it */
    for (size_t w = 0; w < written.size(); w++)
        if (written[w].is(syntax_kind::type_id) && written[w].size() == 2 &&
            written[w][1].is(preprocessing_op_or_punc::ELLIPSIS)) {
            if (expansion[w])
                return not_supported_because(
                    id, "temp.variadic",
                    "a template argument with two ellipses");
            expansion[w] = true;
        }
    {
        for (size_t w = 0; w < written.size(); w++) {
            SyntaxElement a = written[w];
            /* [temp.variadic]/5: a pack expansion's pattern, once per
               element of an instantiation's packs (a template's own
               pack expansion is not analysed) */
            uint32_t times = 1;
            if (expansion[w]) {
                token_index first = first_token(a);
                token_index end = first + 1;
                if (!a.is_token())
                    end = a.end_token();
                if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                           preprocessing_op_or_punc::ELLIPSIS))
                    end--;
                /* a partial specialization's own pack, In... (its
                   pattern the pack's name alone): the rest of the
                   primary's pack, deduced when it is matched
                   (matching_specialization) */
                uint32_t own = 0;
                if (end == first + 1 &&
                    tokens[first].kind == token_kind::identifier)
                    own = own_pack_parameter(tokens.identifier(first));
                if (own) {
                    if (arguments.size() < pack) {
                        if (w + 1 != written.size())
                            return not_supported_because(
                                id, "temp.variadic",
                                "an own pack expansion with arguments missing "
                                "before the pack");
                        template_argument v;
                        v.kind = template_argument::kind_t::pack;
                        v.template_entity =
                            template_parameter_entities[own - 1];
                        v.value = entity_table[v.template_entity].value;
                        v.count = UINT32_MAX;
                        arguments.append(make_pack({&v, 1}));
                        return analysis_result::well_formed;
                    }
                    if (pack >= count)
                        return not_supported_because(
                            id, "temp.variadic",
                            "an own pack expansion with arguments missing "
                            "before the pack");
                    template_argument v;
                    v.kind = template_argument::kind_t::pack;
                    v.template_entity = template_parameter_entities[own - 1];
                    v.value = entity_table[v.template_entity].value;
                    v.count = UINT32_MAX;
                    elements.append(v);
                    continue;
                }
                /* a pattern naming the template's own packs (in its own
                   declaration, __enable_if_t<_Pred::value>...): one
                   element of unknown count, the pattern's dependent
                   written type, analysed again with the elements when
                   the template is instantiated */
                /* an alias's pack bound to such a pattern, to mangle its
                   type-id (alias_template_specialization): the element */
                entity_index bound_pattern = 0;
                if (end == first + 1 &&
                    tokens[first].kind == token_kind::identifier)
                    bound_pattern = lookup_unqualified(tokens.identifier(first),
                                                       lookup_filter::any)
                                        .entity;
                if (bound_pattern &&
                    entity_table[bound_pattern].kind ==
                        entity::Kind::dependent_written &&
                    pack < count && arguments.size() >= pack) {
                    template_argument v;
                    v.kind = template_argument::kind_t::pack;
                    v.type = entity_table[bound_pattern].type;
                    v.template_entity = bound_pattern;
                    v.value = UINT32_MAX;
                    v.count = UINT32_MAX;
                    elements.append(v);
                    continue;
                }
                /* [ext:clang_builtin_templates] an expansion of
                   __builtin_dedup_pack: its types, or dependent */
                if (SyntaxElement dedup = dedup_pack_pattern(a)) {
                    owned_array<qualified_type> types;
                    bool dependent = false;
                    VTRY(r, dedup_pack_types(dedup, types, dependent));
                    if (dependent) {
                        if (pack >= count || arguments.size() < pack)
                            return not_supported_because(
                                id, "temp.variadic",
                                "a dependent __builtin_dedup_pack before the "
                                "template parameter pack");
                        elements.append(dependent_pack_element(a));
                        continue;
                    }
                    for (qualified_type t : types) {
                        size_t position = arguments.size();
                        if (position > pack)
                            position = pack;
                        if (position >= count ||
                            entity_table[template_parameter_entities
                                             [ft.first_parameter + position]]
                                    .kind != entity::Kind::typedef_name)
                            return not_supported_because(
                                id, "temp.arg",
                                "a type of __builtin_dedup_pack with no type "
                                "template parameter for it");
                        template_argument v;
                        v.type = t;
                        if (position == pack)
                            elements.append(v);
                        else
                            arguments.append(v);
                    }
                    continue;
                }
                bool own_pattern = false;
                if (!expansion_count(first, end, times, own_pattern) ||
                    own_pattern) {
                    if (!own_pattern || a.is_token() || pack >= count ||
                        arguments.size() < pack)
                        return ill_formed(
                            id,
                            "a template argument pack expansion that cannot be "
                            "expanded",
                            "temp.variadic");
                    elements.append(dependent_pack_element(a));
                    continue;
                }
            }
            for (uint32_t k = 0; k < times; k++) {
                auto position = static_cast<uint32_t>(arguments.size());
                if (position > pack)
                    position = pack;
                /* too many: clang's "too many template arguments" */
                if (position >= count)
                    return not_supported_because(id, "temp.arg",
                                                 "more template arguments than "
                                                 "the template has parameters");
                template_argument v;
                analysis_result r = analysis_result::well_formed;
                substitution_mark mark = mark_substitution();
                if (failed && mentions_invalid_parameter(a))
                    r = analysis_result::ill_formed;
                else {
                    expansion_scope scope(*this, expansion[w], k, true);
                    uint32_t pack_element = 0;
                    if (position == pack)
                        pack_element = static_cast<uint32_t>(elements.size());
                    r = template_argument_for(
                        id, ct, position, a, arguments.data(), v, pack_element);
                }
                if (failed && r == analysis_result::ill_formed &&
                    position < pack && undo_substitution(mark)) {
                    /* [temp.constr.atomic]/3: this one only */
                    while (failed->size() < count)
                        failed->append(false);
                    (*failed)[position] = true;
                    any_failed = true;
                    v = template_argument();
                    r = analysis_result::well_formed;
                }
                if (r != analysis_result::well_formed)
                    return r;
                if (position == pack)
                    elements.append(v);
                else
                    arguments.append(v);
            }
        }
    }
    /* [temp.arg]/4: the parameters after those given take their default
       template-arguments; one without is clang's "too few template
       arguments" */
    owned_array<bool> set;
    for (uint32_t i = 0; i < count; i++)
        set.append(i < arguments.size() || i == pack);
    if (any_failed && arguments.size() < count)
        return not_supported_because(id, "temp.constr.atomic",
                                     "an argument that failed to substitute "
                                     "before a defaulted one");
    while (arguments.size() < count)
        arguments.append(template_argument());
    if (pack < count)
        arguments[pack] = make_pack({elements.data(), elements.size()});
    /* a default the arguments make ill-formed: [impl.clang] clang reports it at
       the default, "in instantiation of default argument" the use; neither
       declaration is judged */
    analysis_result r = default_template_arguments(id, ct, arguments, set);
    if (r == analysis_result::ill_formed) {
        if (substituting)
            return r;
        return ill_formed(id,
                          "a default template argument that is ill-formed here",
                          "temp.arg");
    }
    return r;
}

/* the template parameter pack name names from the current scope (a
   partial specialization's own, not bound to elements), its index in
   template_parameter_entities plus one; else 0 */
uint32_t semantic_analysis::own_pack_parameter(uint32_t name) const
{
    for (entity_index s = current_scope;; s = entity_table[s].enclosing) {
        entity_index e = entity_table.find(s, name);
        if (e) {
            /* the last slot holding e that is a pack's */
            uint32_t found = 0;
            for (uint32_t k = first_parameter_slot(e); k;
                 k = parameter_slot_next[k - 1])
                if (k > found && template_parameter_is_pack(k - 1))
                    found = k;
            return found;
        }
        if (!s)
            return 0;
    }
}

static token_index default_argument_start(SyntaxElement e)
{
    if (e.is_token())
        return e.token();
    return e.first_token();
}

/* the position of the parameter among template_parameter_entities[first ..
   + count) that the token at names by itself (not as a member after "::",
   "." or "->"), count when it names none */
uint32_t semantic_analysis::parameter_position_named(token_index at,
                                                     uint32_t first,
                                                     uint32_t count) const
{
    if (tokens[at].kind != token_kind::identifier)
        return count;
    if (at > 0 && tokens[at - 1].kind == token_kind::operator_or_punctuator) {
        preprocessing_op_or_punc op =
            preprocessing_op_or_punc_primary(tokens[at - 1].op_or_punc);
        if (op == preprocessing_op_or_punc::COLON_COLON ||
            op == preprocessing_op_or_punc::DOT ||
            op == preprocessing_op_or_punc::ARROW)
            return count;
    }
    uint32_t name = tokens.identifier(at);
    for (uint32_t i = 0; i < count; i++)
        if (entity_table[template_parameter_entities[first + i]].name == name)
            return i;
    return count;
}

/* [temp.over.link]/5: whether two non-type template-parameters, of the
   heads template_parameter_entities[first ..] and [other_first ..], are
   written with the same tokens up to their default template-argument, each
   head's own parameter names standing for the other's at the same position
   ([temp.over.link]/6: the names do not matter), naming a type that depends
   on template parameters */
bool semantic_analysis::same_dependent_parameter_type(SyntaxRef a, SyntaxRef b,
                                                      uint32_t first,
                                                      uint32_t other_first,
                                                      uint32_t count)
{
    template_parameter_parts x, y;
    if (!template_parameter_form(a, x) || !template_parameter_form(b, y))
        return false;
    token_index ea = a.end_token(), eb = b.end_token();
    /* (the default-argument follows the "=") */
    if (x.has_default)
        ea = default_argument_start(x.default_argument) - 1;
    if (y.has_default)
        eb = default_argument_start(y.default_argument) - 1;
    if (ea - a.first_token() != eb - b.first_token())
        return false;
    for (uint32_t i = 0; i < ea - a.first_token(); i++) {
        token_index p = a.first_token() + i, q = b.first_token() + i;
        uint32_t k = parameter_position_named(p, first, count);
        if (k != parameter_position_named(q, other_first, count))
            return false;
        if (k == count && !same_token_spelling(p, q))
            return false;
    }
    return ea > a.first_token();
}

/*
 * [temp.over.link]/7: whether f is equivalent to the template declared by
 * n, whose template-parameters are template_parameter_entities[first ..
 * + count) and whose function type is type: the same template-head and
 * requires-clauses, and the function types the same once each of f's
 * parameters is the other's.
 */
bool semantic_analysis::equivalent_template(const function_template &f,
                                            SyntaxRef n, uint32_t first,
                                            uint32_t count, qualified_type type,
                                            bool signature_only)
{
    if (f.parameter_count != count ||
        (!signature_only &&
         (!same_template_parameters(first, f.first_parameter, count) ||
          !same_constraints(f.declaration, n))))
        return false;
    /* two definitions: [impl.clang] clang reports a redefinition; analysis
       does not claim it for a non-type parameter (a refusal holds the name) */
    bool both_defined = f.definition && n.size() &&
                        n[n.size() - 1].is(syntax_kind::function_definition);
    /* [temp.over.link]: two function template definitions with dependent
       return types (e.g. enable_if<cond1, R>::type vs enable_if<cond2, R>::type)
       are distinct SFINAE overloads, not redefinitions */
    if (both_defined) {
        const struct type &ft = type_table[type.unqualified()];
        if (ft.kind == type::Kind::function &&
            type_table[ft.operand.unqualified()].kind == type::Kind::dependent)
            return false;
    }
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (uint32_t i = 0; i < count; i++) {
        values.append(template_argument());
        set.append(false);
    }
    if (!deduce_type(entity_table[f.entity].type, type, values, set, true))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        entity_index pe = template_parameter_entities[first + i];
        if (!set[i])
            continue;
        if (entity_table[pe].kind == entity::Kind::template_entity &&
            !template_parameter_is_pack(first + i)) {
            /* a template template-parameter: f's names n's own */
            if (values[i].kind != template_argument::kind_t::template_name ||
                values[i].value != pe.index())
                return false;
        } else if (template_parameter_is_pack(first + i)) {
            if (values[i].kind == template_argument::kind_t::type) {
                if (entity_table[pe].kind != entity::Kind::typedef_name ||
                    !(values[i].type == entity_table[pe].type))
                    return false;
            } else {
                if (values[i].kind != template_argument::kind_t::pack ||
                    values[i].count != 1)
                    return false;
                const template_argument &el = pack_arguments[values[i].value];
                if (el.kind != template_argument::kind_t::pack ||
                    el.count != UINT32_MAX || el.template_entity != pe)
                    return false;
            }
        } else if ((f.friend_class || friend_allowed || !both_defined) &&
                   entity_table[pe].kind != entity::Kind::typedef_name &&
                   values[i].kind == template_argument::kind_t::value &&
                   values[i].template_entity) {
            /* a friend template's non-type parameter: the argument is the
               parameter itself, value-dependent (elsewhere the equivalence
               of such templates is not claimed) */
            if (values[i].template_entity != pe)
                return false;
        } else if (entity_table[pe].kind != entity::Kind::typedef_name ||
                   !(values[i].type == entity_table[pe].type)) {
            return false;
        }
    }
    return true;
}

/*
 * [temp.param]/12: "A template-parameter shall not be given default
 * arguments by two different declarations in the same scope"; /10: "The
 * set of default template-arguments available for use is obtained by
 * merging the default arguments from all prior declarations": the new
 * declaration's parameters take the prior declaration's defaults, which
 * keep the prior declaration's parameter names
 * (template_parameter_default_names).
 */
analysis_result
semantic_analysis::merge_template_defaults(SyntaxRef n, uint32_t old_first,
                                           uint32_t new_first, uint32_t count,
                                           bool require_trailing_defaults)
{
    for (uint32_t i = 0; i < count; i++) {
        SyntaxRef before = template_parameter_nodes[old_first + i];
        if (!template_parameter_has_default(before))
            continue;
        if (template_parameter_has_default(
                template_parameter_nodes[new_first + i]))
            return ill_formed(
                n,
                "a template-parameter shall not be given default "
                "template-arguments by two different declarations",
                "temp.param");
        template_parameter_nodes[new_first + i] = before;
        template_parameter_default_names[new_first + i] =
            template_parameter_default_names[old_first + i];
    }
    if (require_trailing_defaults) {
        /* [temp.param]/14 on the merged defaults (clang's error is the
           definition's) */
        for (uint32_t i = 1; i < count; i++)
            if (template_parameter_has_default(
                    template_parameter_nodes[new_first + i - 1]) &&
                !template_parameter_has_default(
                    template_parameter_nodes[new_first + i]))
                return not_supported_because(
                    n, "temp.param",
                    "merged defaults with a parameter lacking one after a "
                    "defaulted one");
    }
    return analysis_result::well_formed;
}

/*
 * [temp.arg.template]/4 (P0522): a template template-parameter TT<T> matches
 * a template with more parameters when those are defaulted; TT<T> names the
 * specialization whose remaining arguments are the defaults, substituted
 * with the arguments before them ([temp.param]/12)
 */
semantic_analysis::DefaultsMatch
semantic_analysis::trailing_arguments_are_defaults(entity_index c,
                                                   uint32_t given)
{
    template_ref ct = entity_table[specialized_template(c)].template_record;
    if (!ct)
        return DefaultsMatch::unknown;
    const function_template t = function_templates[ct];
    uint32_t count = specialization_argument_count(c);
    if (count != t.parameter_count || given > count)
        return DefaultsMatch::unknown;
    owned_array<template_argument> arguments;
    owned_array<bool> set;
    for (uint32_t i = 0; i < count; i++) {
        template_parameter_parts form;
        if (i >= given &&
            (!template_parameter_form(
                 template_parameter_nodes[t.first_parameter + i], form) ||
             !form.has_default))
            return DefaultsMatch::no;
        arguments.append(specialization_template_argument(c, i));
        set.append(i < given);
    }
    size_t unsupported_before = unsupported.size();
    analysis_result r;
    {
        diagnostics_suppressed_if hush(diagnostics, true);
        substituting++;
        r = default_template_arguments(SyntaxRef(), ct, arguments, set);
        substituting--;
    }
    unsupported.resize(unsupported_before);
    if (r != analysis_result::well_formed)
        return DefaultsMatch::unknown;
    for (uint32_t i = given; i < count; i++)
        if (!(arguments[i] == specialization_template_argument(c, i)))
            return DefaultsMatch::no;
    return DefaultsMatch::yes;
}

bool semantic_analysis::same_template_parameters(uint32_t first,
                                                 uint32_t other_first,
                                                 uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        const entity &a = entity_table[template_parameter_entities[first + i]];
        const entity &b =
            entity_table[template_parameter_entities[other_first + i]];
        if (a.kind != b.kind || template_parameter_is_pack(first + i) !=
                                    template_parameter_is_pack(other_first + i))
            return false;
        /* (a non-type parameter's type: the same, or each list's type
           parameter at the same position, template<class T, T...>) */
        if (a.kind == entity::Kind::none && !(a.type == b.type)) {
            uint32_t at =
                own_type_parameter_position(a.type, a.enclosing, first);
            if (at == UINT32_MAX) {
                /* a dependent type written the same in both heads
                   (template<class C, typename C::T>: [temp.over.link]/5's
                   equivalent expressions as the same tokens); another
                   spelling is not judged */
                if (!same_dependent_parameter_type(
                        template_parameter_nodes[first + i],
                        template_parameter_nodes[other_first + i], first,
                        other_first, count))
                    return false;
            } else if (a.type.cv() != b.type.cv() ||
                       at != own_type_parameter_position(b.type, b.enclosing,
                                                         other_first))
                return false;
        }
        if (a.kind == entity::Kind::template_entity) {
            /* template template-parameters: their own parameters */
            const function_template x = function_templates[a.template_record];
            const function_template y = function_templates[b.template_record];
            if (x.parameter_count != y.parameter_count ||
                !same_template_parameters(x.first_parameter, y.first_parameter,
                                          x.parameter_count))
                return false;
            /* ([temp.param]/17: a default of an inner parameter that the
               other head does not repeat is not judged) */
            for (uint32_t k = 0; k < x.parameter_count; k++) {
                template_parameter_parts p, q;
                if (!template_parameter_form(
                        template_parameter_nodes[x.first_parameter + k], p) ||
                    !template_parameter_form(
                        template_parameter_nodes[y.first_parameter + k], q) ||
                    p.has_default != q.has_default)
                    return false;
            }
        }
    }
    return true;
}

/* a template's entity named name in outer, declared by n
   (function_templates[index]), and its record of parameters
   template_parameter_entities[first .. + count); [basic.link]/4: a name of
   an unnamed namespace has internal linkage */
semantic_analysis::function_template
semantic_analysis::new_template(uint32_t name, entity_index outer, SyntaxRef n,
                                uint32_t index, uint32_t first, uint32_t count)
{
    /* the declaration's analysis may have instantiated templates, whose
       records came since index was taken ([temp.inst]/2): the record, and
       with it the parameters, go at the end */
    if (index != function_templates.size()) {
        index = static_cast<uint32_t>(function_templates.size());
        for (uint32_t i = 0; i < count; i++) {
            entity_index e = template_parameter_entities[first + i];
            if (entity_table[e].kind != entity::Kind::template_entity)
                entity_table[e].template_record = template_ref::at(index);
        }
    }
    entity_index t =
        entity_table.make(entity::Kind::template_entity, name, outer);
    entity_table[t].template_record = template_ref::at(index);
    entity_table[t].linkage_of_name = entity::Linkage::external;
    if (within_unnamed_namespace(outer))
        entity_table[t].linkage_of_name = entity::Linkage::internal;
    entity_table.add_declaration(t, n);
    function_template record;
    record.entity = t;
    record.declaration = n;
    record.first_parameter = first;
    record.parameter_count = count;
    return record;
}

/* the template's name in outer, held by an entity of its own
   (held_by_template), and its record kept */
void semantic_analysis::hold_template_name(function_template &record,
                                           uint32_t name, entity_index outer)
{
    entity_index held = entity_table.make(entity::Kind::none, name, outer);
    entity_table[held].held_by_template = true;
    entity_table.bind(outer, name, held);
    record.name = held;
    function_templates.append(record);
}

/* the number of a simple-declaration's leading attribute-specifier-seqs
   and gnu-attribute-specifiers whose attributes change nothing vcc
   generates */
uint32_t
semantic_analysis::attributes_without_effect_before(SyntaxRef declaration) const
{
    uint32_t k = 0;
    while (k < declaration.size() &&
           class_head_attributes_without_effect(declaration[k]))
        k++;
    return k;
}

/* [temp.variadic]/7: whether each of the tokens [first, end) that is the
   pack's name is within the pattern of a pack expansion: an ellipsis
   follows it that ends the template argument or parenthesized element it
   is in, or one enclosing it (A..., tuple<A>&..., x<y<A::v>...>), not a
   sibling's (res<A, B...>) */
bool semantic_analysis::pack_only_expanded(uint32_t name, token_index first,
                                           token_index end) const
{
    auto is = [&](token_index t, preprocessing_op_or_punc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    for (token_index t = first; t < end; t++) {
        if (tokens[t].kind != token_kind::identifier ||
            tokens.identifier(t) != name)
            continue;
        /* sizeof...(A) names the pack and expands it ([expr.sizeof]/5) */
        if (t >= first + 3 && t + 1 < end &&
            tokens[t - 3].kind == token_kind::keyword &&
            syntax_parser.keyword_of(tokens[t - 3]) ==
                standard_keyword::sizeof_ &&
            is(t - 2, preprocessing_op_or_punc::ELLIPSIS) &&
            is(t - 1, preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
            is(t + 1, preprocessing_op_or_punc::RIGHT_PARENTHESIS))
            continue;
        /* depth of brackets from the name's; level the element the scan
           is in, sibling once a comma passed into the next element */
        int depth = 0, level = 0;
        bool sibling = false, expanded = false;
        for (token_index u = t + 1; u < end && !expanded; u++) {
            if (is(u, preprocessing_op_or_punc::LESS) ||
                is(u, preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
                is(u, preprocessing_op_or_punc::LEFT_BRACKET))
                depth++;
            else if (is(u, preprocessing_op_or_punc::GREATER) ||
                     is(u, preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
                     is(u, preprocessing_op_or_punc::RIGHT_BRACKET))
                depth--;
            else if (is(u, preprocessing_op_or_punc::GREATER_GREATER))
                depth -= 2;
            else if (is(u, preprocessing_op_or_punc::COMMA) && depth == level)
                sibling = true;
            else if (is(u, preprocessing_op_or_punc::ELLIPSIS) &&
                     depth == level && !sibling)
                expanded = true;
            if (depth < level) {
                level = depth;
                sibling = false;
            }
        }
        if (!expanded)
            return false;
    }
    return true;
}

} // namespace cplusplus
