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
 * it waits for, by what it declares, so that vtest cxx-sema's list of what is
 * unsupported says which kind of template blocks most.  hold_names (called
 * for any declaration that is not well-formed) keeps the names they
 * declare, marked as a template's ([temp.names]).
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include <algorithm>

#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* a nested-name-specifier's components' kinds into out: i an identifier,
   t a simple-template-id */
static void qualifier_form(SyntaxRef nested, char (&out)[16])
{
    size_t n = 0;
    for (SyntaxElement part : nested.elements()) {
        if (n >= 12)
            break;
        if (part.is(SyntaxKind::SimpleTemplateId))
            out[n++] = 't';
        else if (part.is_identifier())
            out[n++] = 'i';
    }
    out[n] = 0;
}

/* [temp.expl.spec]/5: "Members of an explicitly specialized class
   template are defined in the same manner as members of normal classes, and
   not using the template<> syntax": the explicit specialization that the
   nested-name-specifier of a member template's definition, t, names, or 0.
   A specifier that uses a name of t's template-head names no such class */
Optional<sema::Class>
SemanticAnalysis::explicit_specialization_nominated(TemplateDeclaration t,
                                                    SyntaxRef nested)
{
    SyntaxRef head = t.template_head();
    if (!head)
        return {};
    for (TokenIndex i = nested.first_token(); i < nested.end_token(); i++) {
        if (tokens[i].kind != TokenKind::Identifier)
            continue;
        for (TokenIndex k = head.first_token(); k < head.end_token(); k++)
            if (tokens[k].kind == TokenKind::Identifier &&
                tokens.identifier(k) == tokens.identifier(i))
                return {};
    }
    Optional<sema::Class> c = plain_class_nominated(nested);
    if (!c)
        return {};
    /* the specialization itself, or a member class of one
       (channel<void>::read_op) */
    sema::Scope around = scope_at(c.value());
    while (!around.namespace_scope() &&
           entity_table[around].kind == Entity::Kind::ClassType) {
        if (is_explicit_specialization(around.to_class()))
            return c;
        around = around.parent();
    }
    return {};
}

/*
 * [temp.pre]/1: "A template defines a family of classes, functions, or
 * variables, an alias for a family of types, or a concept."
 */
AnalysisResult SemanticAnalysis::template_declaration(TemplateDeclaration t)
{
    /* [temp.concept]/1: "A concept is a template that defines constraints
       on its template arguments." */
    if (auto c = t.concept_definition())
        return concept_definition(t, c);
    return t.declaration().visit(Overloaded{
        /* [temp.fct]/1: "A function template defines an unbounded set of
           related functions." */
        [&](FunctionDefinition f) {
            defaulted_or_deleted_extension(f);
            /* [temp.mem.func]/1: "A member function of a class template
               may be defined outside of the class template definition in
               which it is declared." */
            if (SyntaxRef nested = out_of_class_nested(f))
                if (Optional<sema::Class> c =
                        explicit_specialization_nominated(t, nested))
                    return define_plain_member_template(t, f, c.value());
            /* [class.dtor]/1: "a nested-name-specifier followed by ~ and
               a class-name that names the same class as the
               nested-name-specifier" (clang: "expected the class name
               after '~' to name the enclosing class") */
            if (out_of_class_destructor_mismatch(f))
                return ill_formed(f,
                                  "expected the class name after '~' to "
                                  "name the enclosing class",
                                  "class.dtor");
            if (out_of_class_member(f) || out_of_class_member_class_function(f))
                return member_definition_of_template(t, f);
            /* [class.ctor]/1: a constructor's declarator-id outside its
               class is a qualified-id that names the constructor
               ([class.qual]/2: by the injected-class-name), not A<T>::A<T>
               (clang: "out-of-line constructor for 'A' cannot have
               template arguments") */
            if (out_of_class_constructor_template_id(f))
                return ill_formed(f,
                                  "an out-of-line constructor cannot have "
                                  "template arguments",
                                  "class.ctor");
            if (SyntaxRef nested = out_of_class_nested(f))
                if (Optional<sema::Class> c = plain_class_nominated(nested))
                    return define_plain_member_template(t, f, c.value());
            return function_template_definition(t, f);
        },
        /* [temp.mem]/1: "A member template can be defined within or
           outside its class definition or class template definition"
           (template<...> template<...> ...) */
        [&](TemplateDeclaration inner) {
            /* [temp.mem.func]/1's member template of a class template,
               defined outside it */
            SyntaxRef d = inner.declaration();
            if (d.is(SyntaxKind::FunctionDefinition) &&
                (out_of_class_member(d) ||
                 out_of_class_member_class_function(d)))
                return member_definition_of_template(t, d, inner);
            /* [temp.mem]/1's member class template of a class template,
               defined outside it */
            /* [temp.static]/1's static data member template, defined
               outside the class template */
            /* [temp.class.spec.mfunc]: and a partial specialization of
               a member variable template (A<T>::v<U *>) */
            if (d.is(SyntaxKind::SimpleDeclaration) &&
                out_of_class_variable_member(d, none_value, false, true))
                return member_definition_of_template(t, d, inner);
            if (d.is(SyntaxKind::SimpleDeclaration)) {
                SyntaxRef only = sole_decl_specifier(d);
                if (only && only.is(SyntaxKind::ClassSpecifier) &&
                    out_of_class_class_member(only, none_value, true))
                    return member_definition_of_template(t, d, inner);
            }
            /* [temp.mem]/1: a member class of a member class template,
               template<class T> template<class U> struct X<T>::Y<U>::D,
               behind a template-head for each class template */
            SyntaxRef innermost = d;
            size_t heads = 2;
            while (innermost.is(SyntaxKind::TemplateDeclaration) &&
                   innermost.size() == 2) {
                innermost = innermost.template_declaration().declaration();
                heads++;
            }
            if (innermost.is(SyntaxKind::SimpleDeclaration) &&
                member_class_of_member_template(innermost, heads, none_value))
                return member_definition_of_template(t, innermost, inner);
            /* what the nested template declaration is, for the detail */
            if (d.is(SyntaxKind::FunctionDefinition)) {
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
            if (d.is(SyntaxKind::SimpleDeclaration)) {
                /* by form: the qualifier's components (i an identifier, t a
                   simple-template-id) of a class definition or of a
                   variable's declarator-id */
                char form[16] = "";
                const char *kind = "other";
                SyntaxRef only = sole_decl_specifier(d);
                if (only && only.is(SyntaxKind::ClassSpecifier)) {
                    kind = "a class definition";
                    auto head = only.class_specifier().class_head();
                    DeclarationTail heading(head, 0);
                    DeclarationTail name_parts(SyntaxRef(heading.second), 0);
                    if (head && head.size() == 2 &&
                        heading.second.is(SyntaxKind::ClassHeadName) &&
                        name_parts.count == 2 &&
                        name_parts.first.is(SyntaxKind::NestedNameSpecifier))
                        qualifier_form(name_parts.first, form);
                    else
                        kind = "a class definition without a qualifier";
                } else if (d.size() == 3) {
                    SyntaxElement q = first_element(d.elements(1));
                    if (q.is(SyntaxKind::InitDeclarator) && q.size())
                        q = first_element(q.elements());
                    if (q.is(SyntaxKind::QualifiedId) && q.size() == 2 &&
                        first_element(q.elements())
                            .is(SyntaxKind::NestedNameSpecifier)) {
                        kind = "a variable";
                        qualifier_form(first_element(q.elements()), form);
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
            SyntaxElement declared = last_element(e.elements());
            if (e.size() == 4 && !declared.is_token())
                at = declared;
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
                                          Optional<TokenIndex &> name,
                                          bool partial)
{
    if (!only || !only.is(SyntaxKind::ClassSpecifier))
        return 0;
    auto head = only.class_specifier().class_head();
    DeclarationTail heading(head, 0);
    DeclarationTail name_parts(SyntaxRef(heading.second), 0);
    if (!head || head.size() < 2 ||
        !heading.second.is(SyntaxKind::ClassHeadName) ||
        name_parts.count != 2 ||
        !name_parts.first.is(SyntaxKind::NestedNameSpecifier) ||
        !first_element(name_parts.first.elements())
             .is(SyntaxKind::SimpleTemplateId))
        return 0;
    /* [temp.class.spec]/6: a member class template of a member class,
       O<T>::C::X<U*>, of its partial specializations only */
    SyntaxElement nested = name_parts.first;
    SyntaxElement class_name = name_parts.second;
    bool member_class = partial && nested.size() == 4 &&
                        first_element(nested.elements(2)).is_identifier() &&
                        class_name.is(SyntaxKind::SimpleTemplateId);
    /* (or a member class of a member class, O<T>::C::D, at any depth,
       O<T>::B::C::D) */
    bool deeper = nested.size() >= 4 && nested.size() % 2 == 0 &&
                  class_name.is_identifier();
    for (uint32_t i = 2; deeper && i < nested.size(); i += 2)
        deeper = first_element(nested.elements(i)).is_identifier();
    if (nested.size() != 2 && !member_class && !deeper)
        return {};
    /* ... or a partial specialization's simple-template-id, O<T>::X<U*>
       ([temp.class.spec]/5) */
    if (partial && class_name.is(SyntaxKind::SimpleTemplateId)) {
        if (name)
            name.value() = class_name.first_token();
        return first_element(nested.elements());
    }
    if (!class_name.is_identifier())
        return 0;
    if (name)
        name.value() = class_name.token();
    return first_element(nested.elements());
}

/* [dcl.enum]'s enum-head-name with a nested-name-specifier, the last of
   its parts a simple-template-id */
VPRIV SyntaxRef out_of_class_member_enum(SyntaxRef only,
                                         Optional<TokenIndex &> name)
{
    if (!only || !only.is(SyntaxKind::EnumSpecifier) || !only.size())
        return 0;
    SyntaxElement head = first_element(only.elements());
    if (!head.is(SyntaxKind::EnumHead))
        head = only;
    for (SyntaxElement part : head.elements()) {
        if (!part.is(SyntaxKind::EnumHeadName) || part.size() != 2 ||
            !first_element(part.elements())
                 .is(SyntaxKind::NestedNameSpecifier) ||
            !last_element(part.elements()).is_identifier())
            continue;
        SyntaxElement nested = first_element(part.elements());
        if (nested.size() < 2 ||
            !first_element(nested.elements(nested.size() - 2))
                 .is(SyntaxKind::SimpleTemplateId))
            return 0;
        if (name)
            name.value() = last_element(part.elements()).token();
        return nested;
    }
    return 0;
}

/* a variable declaration's declarator-id N::v, plain or with an initializer
   (no ptr-operators or array): the nested-name-specifier N::, else 0 */
static SyntaxRef variable_declarator_nested(SyntaxRef declaration,
                                            uint32_t skip)
{
    SyntaxTail parts(declaration, skip);
    if (parts.size() != 3)
        return 0;
    SyntaxElement q = parts[1];
    if (q.is(SyntaxKind::InitDeclarator) && q.size())
        q = first_element(q.elements());
    if (!q.is(SyntaxKind::QualifiedId) || q.size() != 2)
        return 0;
    SyntaxElement nested = first_element(q.elements());
    if (!nested.is(SyntaxKind::NestedNameSpecifier))
        return 0;
    return nested;
}

/* a template-declaration whose declaration is a simple-declaration */
AnalysisResult
SemanticAnalysis::template_simple_declaration(TemplateDeclaration t,
                                              SimpleDeclaration s)
{
    /* a function template's declaration or a variable template of several
       declarators: which needs the declarator's type */
    if (s.init_declarator_list().is(SyntaxKind::InitDeclaratorList))
        return not_supported_because(
            t, "temp.pre",
            "a templated simple-declaration with several declarators");
    /* [temp.class]/1: "A class template defines the layout and operations
       for an unbounded set of related types." (a declaration with no
       declarator: a class's) */
    SyntaxRef only = sole_decl_specifier(s);
    /* [ext:gnu_attributes] (... or with GNU attributes after its body
       that change nothing vcc generates: union Tu { T b; }
       __attribute__((transparent_union)), which clang ignores in C++) */
    if (!only && s.size() == 2) {
        SyntaxElement seq = first_element(s.elements());
        if (seq.is(SyntaxKind::DeclSpecifierSeq) && seq.size() == 2 &&
            first_element(seq.elements()).is(SyntaxKind::ClassSpecifier) &&
            first_element(seq.elements(1))
                .is(SyntaxKind::GnuAttributeSpecifier) &&
            class_head_attributes_without_effect(
                first_element(seq.elements(1))))
            only = first_element(seq.elements());
    }
    if (only && only.is(SyntaxKind::ClassSpecifier)) {
        if (out_of_class_class_member(only)) {
            /* [temp.expl.spec]/5: a member class template of an explicit
               specialization, defined as a normal class's
               (template<class U> struct A<char>::C {};) */
            DeclarationTail heading(only.class_specifier().class_head(), 0);
            SyntaxRef nested =
                first_element(SyntaxRef(heading.second).elements());
            if (explicit_specialization_nominated(t, nested))
                return class_template_definition(t, only);
            return member_definition_of_template(t, s);
        }
        return class_template_definition(t, only);
    }
    if (out_of_class_member_enum(only, none_value))
        return member_definition_of_template(t, s);
    /* [temp.class]/1's declaration without a definition (template<class T>
       struct S;) */
    if (only && only.is(SyntaxKind::ElaboratedTypeSpecifier))
        return class_template_declaration(t, only);
    /* [temp.pre]/1: a variable template, its one init-declarator with an
       initializer, after attributes without effect (libc++'s deprecated
       is_pod_v) */
    uint32_t lead = attributes_without_effect_before(s);
    uint32_t gnu_before = leading_gnu_attributes(s);
    DeclarationTail leading(s, lead);
    if (s.size() == 3 + lead &&
        leading.first.is(SyntaxKind::DeclSpecifierSeq) &&
        leading.second.is(SyntaxKind::InitDeclarator)) {
        /* (a specialization's template-id after attributes: no rules
           yet) */
        SyntaxElement item = leading.second;
        if (lead &&
            first_element(item.elements()).is(SyntaxKind::SimpleTemplateId))
            return not_supported_because(
                t, "temp.pre",
                "an attributed declaration of a variable specialization");
        if (SyntaxRef id = variable_specialization_id(s))
            return variable_partial_specialization(t, s, id, {});
        /* [dcl.meaning]/1: the same named by a qualified template-id,
           template<class T> constexpr bool N::v<T*> = true; */
        Optional<sema::Scope> qualifier;
        if (SyntaxRef id = qualified_variable_specialization_id(s, qualifier))
            return variable_partial_specialization(t, s, id, qualifier);
        /* [temp.static]/1: a static data member of a class template,
           defined outside it */
        if (out_of_class_variable_member(s)) {
            if (SyntaxRef nested = variable_declarator_nested(s, lead))
                if (explicit_specialization_nominated(t, nested))
                    return variable_template_definition(t, s);
            return member_definition_of_template(t, s);
        }
        return variable_template_definition(t, s);
    }
    /* [temp.class.spec]/1: a partial specialization of a variable
       template declared without an initializer (template<class T> int
       v<T*>;), named plainly or through its namespace */
    DeclarationTail plain(s, 0);
    if (s.size() == 3 && !lead &&
        plain.first.is(SyntaxKind::DeclSpecifierSeq)) {
        if (SyntaxRef id = variable_specialization_id(s))
            return variable_partial_specialization(t, s, id, {});
        Optional<sema::Scope> qualifier;
        if (SyntaxRef id = qualified_variable_specialization_id(s, qualifier))
            return variable_partial_specialization(t, s, id, qualifier);
        /* [temp.class.spec]/6: in a namespace that does not enclose the
           template's (clang: "... not in class 'A' or an enclosing
           namespace") */
        if (variable_specialization_misplaced &&
            current_scope.namespace_scope())
            return ill_formed(t,
                              "a variable partial specialization declared "
                              "outside the namespaces enclosing its template",
                              "temp.class.spec");
    }
    /* [temp.static]/1: a static data member of a class template defined
       outside it without an initializer (template<class T> int S<T>::m;) */
    if (s.size() == 3 + gnu_before && out_of_class_variable_member(s)) {
        /* [temp.expl.spec]/5: a member of an explicit specialization is
           defined as a normal class's (template<class E, class T> const T
           A<void>::v;) */
        if (SyntaxRef nested = variable_declarator_nested(s, gnu_before))
            if (explicit_specialization_nominated(t, nested))
                return variable_template_definition(t, s);
        return member_definition_of_template(t, s);
    }
    /* [temp.fct]/1: a function template's declaration (template<class T>
       T f(T);), one declarator not in an init-declarator-list */
    /* [temp.pre]/1: a variable template without an initializer
       (template<class T> int v;), its one declarator not an
       init-declarator; [basic.def]/2: a definition */
    if (s.size() == 3 + lead && !lead &&
        plain.first.is(SyntaxKind::DeclSpecifierSeq) &&
        plain.second.is_identifier()) {
        /* [dcl.fct]/13: "A typedef of function type may be used to
           declare a function": of a function template too (template<class
           T> ftype f;) */
        SyntaxElement only_name = first_element(plain.first.elements());
        if (plain.first.size() == 1 && only_name.is_identifier()) {
            LookupResult named = lookup_unqualified(
                tokens.identifier(only_name.token()), LookupFilter::Any);
            if (named.entity &&
                entity_table[named.entity].kind == Entity::Kind::TypedefName &&
                type_table[entity_table[named.entity].type.unqualified()]
                        .kind == Type::Kind::Function)
                return function_template_definition(t, s);
        }
        return variable_template_definition(t, s);
    }
    /* ... of array type (template<class T> extern T v[];): an identifier
       with array suffixes only, no function's */
    if (s.size() == 3 && plain.first.is(SyntaxKind::DeclSpecifierSeq) &&
        plain.second.is(SyntaxKind::NoptrDeclarator)) {
        DeclaratorParts parts(plain.second);
        bool array_only = parts.direct && parts.id &&
                          parts.id.is_identifier() && parts.noptr &&
                          parts.noptr.size() >= 2;
        for (uint32_t k = 1;
             array_only && parts.noptr && k < parts.noptr.size(); k++)
            if (!first_element(parts.noptr.elements(k))
                     .is(PreprocessingOpOrPunc::LeftBracket) &&
                !first_element(parts.noptr.elements(k))
                     .is(PreprocessingOpOrPunc::RightBracket) &&
                first_element(parts.noptr.elements(k))
                    .parameters_and_qualifiers())
                array_only = false;
        if (array_only)
            return variable_template_definition(t, s);
    }
    /* [temp.mem]/1: a static data member template of a class that is no
       template's, defined outside it without an initializer
       (template<class U> int D::c;) */
    if (s.size() == 3 &&
        s.is(first_element(s.elements()), SyntaxKind::DeclSpecifierSeq) &&
        first_element(s.elements(1)).is(SyntaxKind::QualifiedId) &&
        first_element(s.elements(1)).size() == 2 &&
        first_element(first_element(s.elements(1)).elements(1))
            .is_identifier() &&
        !out_of_class_variable_member(s))
        return variable_template_definition(t, s);
    uint32_t gnu = leading_gnu_attributes(s);
    /* a declarator with a trailing-return-type is a function's
       ([dcl.fct]/1; template<class T> auto f() -> T;) */
    /* (and [dcl.decl]/4's trailing requires-clause) */
    uint32_t trailing = static_cast<bool>(trailing_constraint(t));
    DeclarationTail after_gnu(s, 1 + gnu);
    if (s.size() == 3 + gnu + trailing &&
        (after_gnu.first.is(SyntaxKind::NoptrDeclarator) ||
         after_gnu.first.is(SyntaxKind::PtrDeclarator) ||
         after_gnu.first.is(SyntaxKind::Declarator)))
        return function_template_definition(t, s);
    std::array<char, 160> shape;
    /* (that part may be missing, or a token, which has no kind) */
    const char *part = "none";
    if (1 + gnu < s.size()) {
        if (after_gnu.first.is_token())
            part = "a token";
        else
            part = syntax_kind_name(after_gnu.first.kind());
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
SyntaxElement SemanticAnalysis::head_constraint(SyntaxRef n) const
{
    if (n.is(SyntaxKind::LambdaExpression))
        return lambda_constraint(n);
    SyntaxElement head = first_element(n.elements());
    if (!n.size() || !head.is(SyntaxKind::TemplateHead))
        return {};
    for (SyntaxElement c : head.elements()) {
        if (c.is(SyntaxKind::RequiresClause) && c.size() == 2)
            return last_element(c.elements());
    }
    return {};
}

/* [dcl.decl]/4: a function template's trailing requires-clause, after the
   declarator of its declaration ([class.mem], [dcl.pre]) or of its
   function-definition ([dcl.fct.def.general]/1), or none */
SyntaxElement SemanticAnalysis::trailing_constraint(SyntaxRef n) const
{
    SyntaxElement d = last_element(n.elements());
    if (n.size() != 2 || d.is_token())
        return {};
    if (!d.is(SyntaxKind::FunctionDefinition, SyntaxKind::SimpleDeclaration,
              SyntaxKind::MemberDeclaration))
        return {};
    for (SyntaxElement c : d.elements()) {
        if (c.is(SyntaxKind::RequiresClause) && c.size() == 2)
            return last_element(c.elements());
    }
    return {};
}

AnalysisResult SemanticAnalysis::template_head_parameters(
    SyntaxRef n, OwnedArray<SyntaxRef> &parameters, bool packs,
    bool constrained, bool pack_anywhere, bool type_constraints)
{
    /* [dcl.fct]/18: an abbreviated function template without a
       template-head, its parameters all invented */
    if (n.is(SyntaxKind::FunctionDefinition, SyntaxKind::SimpleDeclaration,
             SyntaxKind::MemberDeclaration)) {
        if (!abbreviated_parameters(n, parameters) || parameters.empty())
            return not_supported_because(
                n, "temp.variadic",
                "a function definition with no template-head or invented "
                "parameters");
        return AnalysisResult::WellFormed;
    }
    DeclarationTail templated(n, 0);
    if (n.size() != 2 || !templated.first.is(SyntaxKind::TemplateHead))
        return not_supported_because(n, "temp.pre",
                                     "a template-declaration that is not a "
                                     "template-head and a declaration");
    /* a member alias template of a class of namespace scope
       (member_template_declaration) is the one member template here */
    sema::Scope top = current_scope;
    while (!top.is_global() &&
           entity_table[top].kind == Entity::Kind::ClassType)
        top = entity_table[top].enclosing;
    bool member_alias =
        entity_table[current_scope].kind == Entity::Kind::ClassType &&
        is_namespace(declared_or_none(top)) &&
        templated.second.is(SyntaxKind::AliasDeclaration);
    /* ... and a member class template (member_template_declaration) */
    bool member_class =
        entity_table[current_scope].kind == Entity::Kind::ClassType &&
        templated.second.is(SyntaxKind::MemberDeclaration);
    /* ... and a member deduction guide ([temp.deduct.guide]) */
    bool member_guide =
        entity_table[current_scope].kind == Entity::Kind::ClassType &&
        is_namespace(declared_or_none(top)) &&
        templated.second.is(SyntaxKind::DeductionGuide);
    /* ... and the template-head of a member variable template's definition
       outside its class (define_template_member), in the scope that binds
       the class's parameters */
    bool member_definition =
        template_member_scope && current_scope == template_member_scope;
    if (!member_alias && !member_class && !member_guide && !member_definition &&
        (!current_scope.namespace_scope() ||
         (defining_class && !friend_allowed)))
        return not_supported_because(
            n, "temp.mem", "a member template of this kind or in this scope");
    /* template-head: template < template-parameter-list >; a
       requires-clause is [temp.constr] */
    SyntaxElement head = templated.first;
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
bool SemanticAnalysis::names_identifier(SyntaxRef p) const
{
    SyntaxRef specifiers = p;
    if (!p.is(SyntaxKind::DeclSpecifierSeq))
        specifiers = first_element(p.elements());
    for (TokenIndex t = specifiers.first_token(); t < specifiers.end_token();
         t++)
        if (tokens[t].kind == TokenKind::Identifier)
            return true;
    return false;
}

AnalysisResult SemanticAnalysis::validate_template_parameters(
    SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, bool packs,
    bool pack_anywhere, bool type_constraints)
{
    /* a type-parameter class identifier_opt, a template template-parameter
       template < type-parameters > class identifier_opt, a
       parameter-declaration decl-specifier-seq identifier_opt, each with =
       and a default template-argument or not: a type-constraint or another
       declarator is a rule of its own */
    for (size_t i = 0; i < parameters.size(); i++) {
        SyntaxRef p = parameters[i];
        TemplateParameterParts x;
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
            for (TokenIndex t = q.first_token(); t < q.end_token(); t++) {
                if (tokens[t].kind != TokenKind::Identifier)
                    continue;
                bool expanded =
                    t + 1 < q.end_token() &&
                    tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
                    tokens[t + 1].op_or_punc == PreprocessingOpOrPunc::Ellipsis;
                if (expanded)
                    continue;
                for (size_t k = 0; k < i; k++) {
                    TemplateParameterParts earlier;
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
        OwnedArray<SyntaxRef> inner;
        if (!template_head_list(x.head, inner) || inner.empty())
            return not_supported_because(p, "temp.arg.template",
                                         "a template template parameter with "
                                         "an unhandled or empty head");
        for (size_t k = 0; k < inner.size(); k++) {
            TemplateParameterParts y;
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
    return AnalysisResult::WellFormed;
}

/*
 * The position among the template's parameters of the type parameter whose
 * type t is (cv-qualified or not), when it is one of the parameters of this
 * template-parameter-list declared before (their entities from
 * template_parameter_entities[first] on, in scope); UINT32_MAX otherwise.
 */
uint32_t SemanticAnalysis::own_type_parameter_position(QualifiedType t,
                                                       sema::Scope scope,
                                                       uint32_t first) const
{
    const struct Type &record = type_table[t.unqualified()];
    if (record.kind != Type::Kind::TemplateParameter)
        return UINT32_MAX;
    sema::Declared q = declared_of(record.entity);
    for (size_t k = first; k < template_parameter_entities.size(); k++)
        if (template_parameter_entities[k] == q &&
            entity_table[q].enclosing == scope)
            return static_cast<uint32_t>(entity_table[q].value);
    return UINT32_MAX;
}

/* whether e is a template template-parameter ([temp.param]/1): a template
   of its own parameters whose record is_parameter */
bool SemanticAnalysis::is_template_template_parameter(sema::Declared e) const
{
    const Entity &named = entity_table[e];
    return named.kind == Entity::Kind::TemplateEntity &&
           named.template_record &&
           named.template_record.number() <= function_templates.size() &&
           function_templates[named.template_record].is_parameter &&
           function_templates[named.template_record].entity == e;
}

/* [temp.param]/1's template template-parameter e: a class template of its
   own parameters (in a scope of their own), never defined */
AnalysisResult SemanticAnalysis::template_template_record(SyntaxRef n,
                                                          SyntaxRef parameter,
                                                          sema::TemplateName e,
                                                          sema::Scope scope)
{
    TemplateParameterParts form;
    template_parameter_form(parameter, form);
    OwnedArray<SyntaxRef> inner;
    template_head_list(form.head, inner);
    auto own = function_templates.size();
    const sema::ScopeDeclaration inner_scope = new_block_scope(scope);
    /* (a template parameter scope: the class an elaborated-type-specifier
       of an inner parameter declares is the enclosing namespace's,
       [basic.scope.pdecl]/7.2) */
    inner_scope.declare_template_scope();
    FunctionTemplate record;
    record.entity = e;
    record.name = e;
    record.declaration = n;
    record.first_parameter = template_parameter_entities.size();
    record.parameter_count = inner.size();
    record.is_class = true;
    record.is_parameter = true;
    VTRY(r, declare_template_parameters(n, inner, inner_scope, own, 0));
    /* [temp.arg.template]/3 matches a placeholder parameter by deduction:
       relaxed_template_match follows auto * (and auto and decltype(auto),
       which have no declarator); a reference (auto &) is not followed */
    for (uint32_t k = 0; k < record.parameter_count; k++) {
        TemplateParameterParts y;
        Optional<sema::Declared> inner_parameter =
            template_parameter_entities[record.first_parameter + k];
        QualifiedType inner_type = entity_table[inner_parameter].type;
        Type::Kind inner_kind = type_table[inner_type.unqualified()].kind;
        if (template_parameter_form(inner[k], y) && y.has_declarator &&
            contains_placeholder(inner_type) &&
            inner_kind != Type::Kind::Pointer)
            return not_supported_because(n, "temp.arg.template",
                                         "a template template parameter with "
                                         "a placeholder declarator");
    }
    entity_table[e].template_record = TemplateRef::at(own);
    new_template(record);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.param]/2: "There is no semantic difference between class and
 * typename in a type-parameter-key."  A type parameter's name is a
 * typedef-name of its template_parameter type; a non-type parameter's
 * (/4: of integral type here) names a value the template's own
 * declarator does not know: an entity of kind none with the parameter's
 * type, which an instantiation binds to a constant.
 */
AnalysisResult SemanticAnalysis::declare_template_parameters(
    SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, sema::Scope scope,
    uint32_t &index, uint32_t reserved)
{
    OwnedArray<uint32_t> template_templates;
    /* [ext:clang_later_edition_features] a template parameter pack before
       C++11 */
    if (!tokens.files.behavior.has(LanguageFeature::VariadicTemplates) &&
        !instantiation_depth)
        for (SyntaxRef p : parameters) {
            TemplateParameterParts form;
            if (template_parameter_form(p, form) && form.pack) {
                /* ([impl.clang] at the ellipsis) */
                TokenIndex at = p.first_token();
                while (
                    at + 1 < p.end_token() &&
                    !is_operator(tokens[at], PreprocessingOpOrPunc::Ellipsis))
                    at++;
                VTRY(r, recoverable_extension_used(
                            DiagnosticId::SemaCxx11Extension, at,
                            "variadic templates"));
            }
        }
    auto first = template_parameter_entities.size();
    /* the template's own parameters stay contiguous: their slots are
       reserved first, a template template-parameter's inner parameters
       (declared as it is met, so that a later parameter's type can use
       it) come after them */
    for (auto parameter : parameters) {
        template_parameter_entities.append({});
        template_parameter_nodes.append(parameter);
        template_parameter_default_names.append(first);
    }
    for (size_t i = 0; i < parameters.size(); i++) {
        SyntaxRef node = parameters[i];
        TemplateParameterParts form;
        if (!template_parameter_form(node, form))
            return not_supported_because(
                node, "temp.param",
                "a template parameter of an unhandled form");
        TokenIndex id = form.id;
        uint32_t name = 0;
        if (form.named)
            name = tokens.identifier(id);
        else if (node.is(SyntaxKind::DeclSpecifierSeq))
            name = invented_parameter_name(node);
        /* [temp.local]/6: "The name of a template-parameter shall not be
           redeclared within its scope (including nested scopes)." */
        if (name && (entity_table.find(scope, name) || name == reserved))
            return ill_formed_at_token(id,
                                       "the name of a template-parameter "
                                       "shall not be redeclared within its "
                                       "scope",
                                       "temp.local");
        Optional<sema::Declared> e;
        if (form.template_template) {
            e = new_entity(Entity::Kind::TemplateEntity, name, scope);
            template_templates.append(static_cast<uint32_t>(i));
            set_template_parameter_entity(first + static_cast<uint32_t>(i), *e);
            VTRY(rr, template_template_record(
                         n, node, template_name_of(index_of(e)), scope));
        } else if (form.type) {
            e = declared_of(new_typedef(name, scope));
            entity_table[e].type = QualifiedType::make(
                type_table.of_entity(Type::Kind::TemplateParameter,
                                     index_of(e)),
                cv_none);
        } else {
            /* the parameter's type, in the scope of those before it */
            sema::Scope saved = current_scope;
            current_scope = scope;
            uint32_t pack_count = 0;
            bool expanded_pack =
                form.pack &&
                expansion_count(first_element(node.elements()).first_token(),
                                first_element(node.elements()).end_token(),
                                pack_count);
            if (expanded_pack) {
                /* [temp.variadic]/5: a non-type template parameter pack whose
                   type expands an enclosing specialization's pack: validate
                   each element's type; each argument's type is substituted per
                   element in substituted_parameter_type */
                for (uint32_t k = 0; k < pack_count; k++) {
                    ExpansionScope exp(*this, true, k);
                    Specified sp;
                    placeholder_allowed = true;
                    AnalysisResult r = decl_specifier_seq(
                        first_element(node.elements()), sp, false);
                    QualifiedType type = sp.type;
                    if (r == AnalysisResult::WellFormed &&
                        form.has_declarator) {
                        DeclaratorMeaning dm;
                        FlagSet pack(pack_declarator, true);
                        FlagSet parameter(template_parameter_declarator, true);
                        r = declarator(node, form.declarator, type, dm);
                        if (r == AnalysisResult::WellFormed &&
                            (!dm.qualifier.is_global() ||
                             dm.qualified_namespace || !dm.pack != !form.pack ||
                             dm.gnu_flags || dm.aligned || dm.template_id ||
                             dm.has_id != form.named))
                            r = not_supported_because(
                                node, "temp.param",
                                "a non-type template parameter "
                                "with an unhandled declarator");
                    }
                    if (r != AnalysisResult::WellFormed) {
                        current_scope = saved;
                        return r;
                    }
                    if (type_table[type.unqualified()].kind ==
                            Type::Kind::Fundamental &&
                        type_table[type.unqualified()].fundamental ==
                            FundamentalType::Void) {
                        current_scope = saved;
                        return ill_formed(
                            node,
                            "a non-type template-parameter cannot be "
                            "declared to have type cv void",
                            "temp.param");
                    }
                    if (type_table[type.unqualified()].kind ==
                            Type::Kind::ClassType &&
                        !made_of_template_parameter(type_table, type) &&
                        tokens.files.behavior.edition <
                            StandardEdition::Cplusplus20) {
                        current_scope = saved;
                        return ill_formed(
                            node,
                            "a non-type template-parameter of class type "
                            "requires C++20",
                            "temp.param");
                    }
                }
                current_scope = saved;
                e = new_held_name(name, scope);
                entity_table[e].type = QualifiedType::make(
                    type_table.of_entity(Type::Kind::Dependent, index_of(e)),
                    cv_none);
            } else {
                Specified sp;
                placeholder_allowed = true;
                AnalysisResult r = decl_specifier_seq(
                    first_element(node.elements()), sp, false);
                QualifiedType type = sp.type;
                if (r == AnalysisResult::WellFormed && form.has_declarator) {
                    DeclaratorMeaning dm;
                    FlagSet pack(pack_declarator, true);
                    FlagSet parameter(template_parameter_declarator, true);
                    r = declarator(node, form.declarator, type, dm);
                    if (r == AnalysisResult::WellFormed &&
                        (!dm.qualifier.is_global() || dm.qualified_namespace ||
                         !dm.pack != !form.pack || dm.gnu_flags || dm.aligned ||
                         dm.template_id || dm.has_id != form.named))
                        r = not_supported_because(
                            node, "temp.param",
                            "a non-type template parameter "
                            "with an unhandled declarator");
                }
                current_scope = saved;
                if (r != AnalysisResult::WellFormed)
                    return r;
                /* [dcl.type]/3: a template-parameter's type-specifiers shall
                   not define a class or enumeration */
                if (sp.declares_class || sp.declares_enumeration)
                    for (TokenIndex t =
                             first_element(node.elements()).first_token();
                         t < first_element(node.elements()).end_token(); t++)
                        if (is_operator(tokens[t],
                                        PreprocessingOpOrPunc::LeftBrace))
                            return ill_formed(node,
                                              "a type shall not be defined in "
                                              "a template-parameter",
                                              "dcl.type");
                /* [temp.param]/9: "A non-type template-parameter cannot be
                   declared to have type cv void." */
                if (type_table[type.unqualified()].kind ==
                        Type::Kind::Fundamental &&
                    type_table[type.unqualified()].fundamental ==
                        FundamentalType::Void)
                    return ill_formed(node,
                                      "a non-type template-parameter cannot be "
                                      "declared to have type cv void",
                                      "temp.param");
                /* [temp.param]/6: before C++20 no non-type template-parameter
                   has a class type */
                if (type_table[type.unqualified()].kind ==
                        Type::Kind::ClassType &&
                    !made_of_template_parameter(type_table, type) &&
                    tokens.files.behavior.edition <
                        StandardEdition::Cplusplus20)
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
                    const struct Type &adjusted =
                        type_table[type.unqualified()];
                    if (adjusted.kind == Type::Kind::Array)
                        type = QualifiedType::make(
                            type_table.pointer_to(adjusted.operand), cv_none);
                    else if (adjusted.kind == Type::Kind::Function)
                        type = QualifiedType::make(type_table.pointer_to(type),
                                                   cv_none);
                }
                /* [temp.dep.constexpr]/2: a parameter type whose array bound is
                   an expression of another parameter (int (*)[sizeof(T)]) is
                   analysed again with the arguments, as one of a parameter's
                   type, and the argument converted to it then */
                bool own_parameter_type = own_type_parameter_position(
                                              type, scope, first) != UINT32_MAX;
                bool placeholder = contains_placeholder(type);
                if ((!own_parameter_type && !placeholder &&
                     !made_of_template_parameter(type_table, type) &&
                     !structural_parameter_type(type)) ||
                    sp.typedef_ || sp.static_ || sp.extern_ || sp.constexpr_ ||
                    sp.inline_ || sp.gnu_flags) {
                    /* [temp.param]/6: "A non-type template-parameter
                       shall have one of the following (possibly
                       cv-qualified) types: a structural type, a type that
                       contains a placeholder type, a placeholder for a
                       deduced class type"; a fundamental type that is not
                       structural (floating-point before C++20, void) or an
                       rvalue reference is none */
                    /* [temp.param]/3 ("A storage class shall not be
                       specified in a template-parameter declaration"), and
                       no other decl-specifier of a function or variable */
                    if (sp.typedef_ || sp.static_ || sp.extern_ ||
                        sp.constexpr_ || sp.inline_)
                        return ill_formed(
                            node,
                            "a storage class, typedef, constexpr or inline "
                            "shall not be specified in a template-parameter "
                            "declaration",
                            "temp.param");
                    Type::Kind k = type_table[type.unqualified()].kind;
                    bool plain = !sp.typedef_ && !sp.static_ && !sp.extern_ &&
                                 !sp.constexpr_ && !sp.inline_ && !sp.gnu_flags;
                    if (plain && !own_parameter_type && !placeholder &&
                        ((k == Type::Kind::Fundamental &&
                          (!is_floating(type) ||
                           tokens.files.behavior.edition <
                               StandardEdition::Cplusplus20)) ||
                         k == Type::Kind::RvalueReference ||
                         k == Type::Kind::Complex || k == Type::Kind::Atomic ||
                         /* ([ext:gnu_vector_size],
                            [ext:clang_ext_vector_type] a vector is one
                            only from C++20, where clang takes it as
                            structural) */
                         ((k == Type::Kind::Vector ||
                           k == Type::Kind::ExtVector) &&
                          tokens.files.behavior.edition <
                              StandardEdition::Cplusplus20)))
                        return ill_formed(node,
                                          "a non-type template-parameter "
                                          "shall have a structural type",
                                          "temp.param");
                    AnalysisResult refused = not_supported(node, "temp.param");
                    const char *why = parameter_refusal_reason(type, sp);
                    last_unsupported_detail(why, strlen(why));
                    return refused;
                }
                e = new_held_name(name, scope);
                /* /6: "the top-level cv-qualifiers on the template-parameter
                   are ignored when determining its type" */
                entity_table[e].type =
                    QualifiedType::make(type.unqualified(), cv_none);
            }
        }
        entity_table[e].value = i;
        entity_table[e].defined = true;
        if (!form.template_template)
            entity_table[e].template_record = TemplateRef::at(index);
        if (name)
            entity_table.bind(scope, name, index_of(e));
        set_template_parameter_entity(first + static_cast<uint32_t>(i), *e);
    }
    if (template_templates.empty())
        return AnalysisResult::WellFormed;
    index = function_templates.size();
    for (size_t i = 0; i < parameters.size(); i++) {
        Optional<sema::Declared> e = template_parameter_entities[first + i];
        if (entity_table[e].kind != Entity::Kind::TemplateEntity)
            entity_table[e].template_record = TemplateRef::at(index);
    }
    return AnalysisResult::WellFormed;
}

/* the usable function template (member: member function template) whose
   name the held entity is, plus one */
TemplateRef
SemanticAnalysis::function_template_of(Optional<sema::Declared> held_declared,
                                       bool member) const
{
    Optional<sema::Declared> held = held_declared;
    if (!held)
        return 0;
    const RecordChains &chains = held_templates();
    for (uint32_t i = chains.first(index_of(held)); i; i = chains.after(i)) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(i)];
        if (!f.unusable && !f.is_class && !f.is_alias && !f.is_variable &&
            is_namespace(declared_or_none(entity_table[f.entity].enclosing)) !=
                member)
            return TemplateRef::from_number(i);
    }
    return 0;
}

/* whether the qualified name whose last component starts at t is a
   typename-specifier's ([temp.res]/5): the type it names is required,
   not one reading of a type-id or an expression */
bool SemanticAnalysis::after_typename(TokenIndex t) const
{
    uint32_t depth = 0;
    while (t.index() > 0) {
        TokenIndex before = t - 1;
        bool keyword = tokens[before].kind == TokenKind::Keyword;
        if (keyword && syntax_parser.keyword_of(tokens[before]) ==
                           StandardKeyword::Typename)
            return !depth;
        if (is_operator(tokens[before], PreprocessingOpOrPunc::Greater))
            depth++;
        else if (is_operator(tokens[before], PreprocessingOpOrPunc::Less) &&
                 depth)
            depth--;
        else if (!depth &&
                 !is_operator(tokens[before],
                              PreprocessingOpOrPunc::ColonColon) &&
                 !(keyword && syntax_parser.keyword_of(tokens[before]) ==
                                  StandardKeyword::Template) &&
                 tokens[before].kind != TokenKind::Identifier)
            return false;
        t = before;
    }
    return false;
}

bool SemanticAnalysis::nonstatic_member_templates_alone(
    Optional<sema::Declared> e_declared) const
{
    Optional<sema::Declared> e = e_declared;
    Optional<sema::Declared> held = member_templates_of(e);
    if (!member_function_template_of(held))
        return false;
    const RecordChains &chains = held_templates();
    uint32_t static_ones = 0;
    for (uint32_t i = chains.first(index_of(held)); i; i = chains.after(i))
        if (!entity_table[function_templates[TemplateRef::from_number(i)]
                              .entity]
                 .nonstatic_member)
            static_ones++;
    return !static_ones;
}

Optional<sema::Declared>
SemanticAnalysis::member_templates_of(Optional<sema::Declared> e) const
{
    if (!e)
        return {};
    if (entity_table[e].kind == Entity::Kind::Function)
        return declared_or_none(entity_table[e].details().member_templates);
    if (entity_table[e].kind == Entity::Kind::None &&
        member_function_template_of(e))
        return e;
    return {};
}

void SemanticAnalysis::function_template_overloads(
    Optional<sema::Declared> held, OwnedArray<TemplateRef> &out) const
{
    out.clear();
    if (!held)
        return;
    /* [namespace.def]/7: members of an inline namespace are treated as if they
       were members of the enclosing namespace for lookup and overload sets */
    bool in_ns = is_namespace(declared_or_none(entity_table[held].enclosing));
    sema::Scope base_ns;
    uint32_t held_id = entity_table[held].name;
    if (in_ns)
        base_ns = declaring_scope(*held).outside_inline_namespaces();
    auto usable = [&](uint32_t i) {
        const FunctionTemplate &f =
            function_templates[TemplateRef::from_number(i)];
        return !f.unusable && !f.is_class && !f.is_alias && !f.is_variable;
    };
    /* the templates the held entity, or one it shadows, holds */
    const RecordChains &chains = held_templates();
    for (Optional<sema::Declared> h = held; h;
         h = declared_or_none(entity_table[h].details().using_shadow_of))
        for (uint32_t i = chains.first(index_of(h)); i; i = chains.after(i))
            if (usable(i))
                out.append(TemplateRef::from_number(i));
    /* and the namespace's of that name, over its inline namespaces */
    if (in_ns) {
        templates_by_identifier.update(function_templates,
                                       [&](const FunctionTemplate &t) {
                                           return entity_table[t.name].name;
                                       });
        for (uint32_t i = templates_by_identifier.first(held_id); i;
             i = templates_by_identifier.after(i)) {
            Optional<sema::Declared> fn = declared_or_none(
                function_templates[TemplateRef::from_number(i)].name);
            if (usable(i) && fn &&
                is_namespace(declared_or_none(entity_table[fn].enclosing)) &&
                declaring_scope(*fn).outside_inline_namespaces() == base_ns)
                out.append(TemplateRef::from_number(i));
        }
    }
    /* in declaration order, each once */
    if (out.size() < 2)
        return;
    std::sort(
        out.begin(), out.begin() + out.size(),
        [](TemplateRef l, TemplateRef r) { return l.number() < r.number(); });
    size_t kept = 0;
    for (size_t i = 0; i < out.size(); i++)
        if (!kept || out[kept - 1] != out[i])
            out[kept++] = out[i];
    out.resize(kept);
}

void SemanticAnalysis::inline_set_functions(
    sema::Declared held, OwnedArray<sema::Function> &out) const
{
    auto add = [&](sema::Function f) {
        for (sema::Function g : out)
            if (g == f)
                return;
        out.append(f);
    };
    auto add_held = [&](sema::Declared h) {
        for (const TemplateNameFunction &x : template_name_functions)
            if (x.name == h.index())
                add(x.function);
    };
    add_held(held);
    sema::Scope scope = declaring_scope(held);
    if (!scope.namespace_scope())
        return;
    /* [namespace.def]/7: "Members of an inline namespace can be used in
       most respects as though they were members of the enclosing
       namespace": the namespace that is no inline one, then its inline
       namespaces and theirs (as function_template_overloads takes their
       templates) */
    scope = scope.outside_inline_namespaces();
    OwnedArray<sema::Scope> set;
    set.append(scope);
    for (size_t i = 0; i < set.size(); i++) {
        if (!entity_table[set[i]].has_using_directive)
            continue;
        for (const UsingDirectiveRecord &u : using_directives) {
            const Entity &nominated = entity_table[u.nominated];
            if (scope_at(u.scope) != set[i] || !nominated.inline_ ||
                scope_at(nominated.enclosing) != set[i])
                continue;
            bool seen = false;
            for (sema::Scope other : set)
                if (other == scope_at(u.nominated))
                    seen = true;
            if (!seen)
                set.append(scope_at(u.nominated));
        }
    }
    uint32_t name = entity_table[held].name;
    for (sema::Scope s : set) {
        Optional<sema::Declared> e = s.bound(name);
        if (!e || *e == held)
            continue;
        if (entity_table[e].kind == Entity::Kind::Function) {
            OwnedArray<sema::Function> chain;
            overload_set(function_or_none(index_of(e)), chain);
            for (sema::Function f : chain)
                add(f);
        } else if (entity_table[e].kind == Entity::Kind::None)
            add_held(*e);
    }
}

TemplateRef
SemanticAnalysis::class_template_of(Optional<sema::Declared> e_declared) const
{
    Optional<sema::Declared> e = e_declared;
    if (!e)
        return 0;
    /* [temp.local]/1: "the injected-class-name can be used as a
       template-name or a type-name.  When it is used with a
       template-argument-list ... it refers to the specified class template
       specialization" */
    if (entity_table[e].kind == Entity::Kind::ClassType &&
        entity_table[e].instantiation)
        return entity_table[specialized_template(index_of(e))].template_record;
    return template_of_form(e, &FunctionTemplate::is_class);
}

TemplateRef
SemanticAnalysis::alias_template_of(Optional<sema::Declared> e_declared) const
{
    Optional<sema::Declared> e = e_declared;
    return template_of_form(e, &FunctionTemplate::is_alias);
}

/* the usable template of the form (is_class, is_alias, is_variable) whose
   name the held entity e is, plus one */
TemplateRef
SemanticAnalysis::template_of_form(Optional<sema::Declared> e_declared,
                                   bool FunctionTemplate::*form) const
{
    Optional<sema::Declared> e = e_declared;
    if (!e)
        return 0;
    const RecordChains &chains = held_templates();
    for (uint32_t i = chains.first(index_of(e)); i; i = chains.after(i))
        if (function_templates[TemplateRef::from_number(i)].*form &&
            !function_templates[TemplateRef::from_number(i)].unusable)
            return TemplateRef::from_number(i);
    return 0;
}

/* the simple-template-id id's template-name, an identifier, looked up
   unqualified or in the qualifier's scope (x), the entity it names or holds (named); false for another
   form */
bool SemanticAnalysis::template_id_name(SyntaxRef id, LookupResult &x,
                                        Optional<sema::Declared> &named,
                                        Optional<sema::Scope> qualifier) const
{
    SyntaxElement template_name = id.simple_template_id().template_name();
    if (!template_name)
        return false;
    uint32_t name = tokens.identifier(template_name.token());
    /* [basic.lookup.qual]: after a nested-name-specifier, in the scope it
       nominates */
    if (qualifier)
        x = lookup_qualified(qualifier.value(), name, LookupFilter::Any);
    else
        x = lookup_unqualified(name, LookupFilter::Any);
    named = x.entity;
    if (!named)
        named = x.unknown_entity;
    return true;
}

/* the dependent type template t's simple-template-id with arguments
   denotes ([temp.dep.type]/9), not instantiated; one per template and
   arguments */
TypeIndex SemanticAnalysis::dependent_specialization(
    sema::TemplateName t, const OwnedArray<TemplateArgument> &arguments)
{
    if (uint32_t k = find_instantiation(t, arguments.data(), arguments.size()))
        return entity_table[instantiations[InstantiationRef::from_number(k)]
                                .specialization]
            .type.unqualified();
    InstantiationRecord record;
    record.template_entity = t;
    record.first_argument = template_arguments.size();
    record.argument_count = arguments.size();
    for (const TemplateArgument &a : arguments)
        template_arguments.append(a);
    auto index = instantiations.size();
    sema::Declared e = declared_of(
        entity_table.make(Entity::Kind::TemplateSpecialization,
                          entity_table[t].name, entity_table[t].enclosing));
    entity_table[e].type = QualifiedType::make(
        type_table.of_entity(Type::Kind::Dependent, e.index()), cv_none);
    entity_table[e].instantiation = InstantiationRef::at(index);
    entity_table[e].linkage_of_name = entity_table[t].linkage_of_name;
    record.specialization = e.index();
    new_specialization(record);
    return entity_table[e].type.unqualified();
}

/* whether a type is made of a template-parameter type, of one at
   position from or after if from is given */
VPRIV bool made_of_template_parameter(const Types &table, QualifiedType t,
                                      Optional<const Entities &> parameters,
                                      uint64_t from)
{
    const struct Type &r = table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::TemplateParameter:
        return !parameters || parameters.value()[r.entity].value >= from;
    case Type::Kind::Dependent:
        /* typename Q::name depends on what Q does */
        if (parameters &&
            parameters.value()[r.entity].kind == Entity::Kind::DependentMember)
            return made_of_template_parameter(
                table,
                QualifiedType::make(
                    type_index_in(parameters.value()[r.entity].value), cv_none),
                parameters, from);
        return true;
    case Type::Kind::BitInt:
        return r.entity &&
               (!parameters || parameters.value()[r.entity].value >= from);
    case Type::Kind::Vector:
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::Matrix:
        if ((r.entity &&
             (!parameters || parameters.value()[r.entity].value >= from)) ||
            (r.second_entity &&
             (!parameters ||
              parameters.value()[r.second_entity].value >= from)))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::ExtVector:
        if (r.entity &&
            (!parameters || parameters.value()[r.entity].value >= from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::Array:
        /* T[N]: N a non-type template-parameter */
        if (r.entity &&
            (!parameters || parameters.value()[r.entity].value >= from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::PointerToMember:
        /* [temp.dep.type]/9: a pointer to member of a dependent class, or
           to a dependent member type */
        if (!r.entity &&
            made_of_template_parameter(
                table, QualifiedType::make(type_index_in(r.bound), cv_none),
                parameters, from))
            return true;
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PackExpansion:
    case Type::Kind::Atomic:
    case Type::Kind::Complex:
    case Type::Kind::BlockPointer:
        return made_of_template_parameter(table, r.operand, parameters, from);
    case Type::Kind::Function: {
        /* [temp.dep.type]/9: noexcept(B), B a non-type template-parameter or
           (no entity) an expression of one */
        if (r.dependent_noexcept &&
            (!parameters ||
             (r.entity && parameters.value()[r.entity].value >= from)))
            return true;
        if (made_of_template_parameter(table, r.operand, parameters, from))
            return true;
        CheckedSpan<const QualifiedType> p = table.parameters(t.unqualified());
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

bool SemanticAnalysis::depends_on_template_parameter(QualifiedType t) const
{
    return made_of_template_parameter(type_table, t);
}

/* whether template argument a is simply the template parameter pe (or its
   unexpanded pack pe...) */
bool SemanticAnalysis::argument_is_parameter(const TemplateArgument &a,
                                             sema::Declared pe) const
{
    return index_of(a.template_entity) == pe.index() ||
           (a.kind == TemplateArgument::KindT::Type && !a.template_entity &&
            a.type == entity_table[pe].type) ||
           (a.kind == TemplateArgument::KindT::Pack && a.count == 1 &&
            pack_arguments[a.value].count == UINT32_MAX &&
            index_of(pack_arguments[a.value].template_entity) == pe.index());
}

/* whether a template argument, or a pack's element, is dependent */
bool SemanticAnalysis::dependent_arguments(
    const OwnedArray<TemplateArgument> &arguments) const
{
    for (const TemplateArgument &a : arguments) {
        if (depends_on_template_parameter(a.type) || a.template_entity)
            return true;
        if (a.kind == TemplateArgument::KindT::Pack) {
            if (a.count == UINT32_MAX)
                return true;
            for (const auto &argument : pack_arguments.run(a.value, a.count))
                if (depends_on_template_parameter(argument.type) ||
                    argument.template_entity || argument.count == UINT32_MAX)
                    return true;
        }
    }
    return false;
}

/* the scope of the template-parameters ([basic.scope.temp]) in outer, the
   parameters declared in it (declare_template_parameters, reserved the
   template's name), the template's record index-to-be and its first
   parameter */
AnalysisResult SemanticAnalysis::template_parameter_scope(
    SyntaxRef n, const OwnedArray<SyntaxRef> &parameters, sema::Scope outer,
    uint32_t reserved, uint32_t &index, sema::Scope &scope, uint32_t &first)
{
    index = function_templates.size();
    const sema::ScopeDeclaration made = new_block_scope(outer);
    made.declare_template_scope();
    scope = made;
    first = template_parameter_entities.size();
    return declare_template_parameters(n, parameters, scope, index, reserved);
}

/* whether a template-parameter without a default follows one with a
   default ([temp.param]/14: "each subsequent template-parameter shall
   either have a default template-argument supplied or be a template
   parameter pack"; LLVM's all_types_equal<T = void, Ts...>) */
bool SemanticAnalysis::default_missing_after_one(
    const OwnedArray<SyntaxRef> &parameters) const
{
    bool defaulted = false;
    for (SyntaxRef p : parameters) {
        TemplateParameterParts x;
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
AnalysisResult SemanticAnalysis::template_id_arguments_in(
    SyntaxRef id, TemplateRef ct, sema::Scope scope,
    OwnedArray<TemplateArgument> &arguments)
{
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    sema::Scope saved_scope = current_scope;
    current_scope = scope;
    AnalysisResult r = template_id_arguments(id, ct, arguments);
    current_scope = saved_scope;
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    return r;
}

/* the items of a comma-separated list (written), each marked whether an
   ellipsis follows it (expansion, [temp.variadic]/5); false for an
   ellipsis that follows none or another */
bool SemanticAnalysis::expansion_list(SyntaxRef list,
                                      OwnedArray<SyntaxElement> &written,
                                      OwnedArray<bool> &expansion) const
{
    for (SyntaxElement a : list.elements()) {
        if (a.is(PreprocessingOpOrPunc::Comma))
            continue;
        if (a.is(PreprocessingOpOrPunc::Ellipsis)) {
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
SyntaxRef SemanticAnalysis::sole_decl_specifier(SyntaxRef declaration) const
{
    SyntaxElement seq = first_element(declaration.elements());
    if (declaration.size() != 2 || !seq.is(SyntaxKind::DeclSpecifierSeq))
        return 0;
    SyntaxElement sole = first_element(seq.elements());
    if (sole.is_token())
        return 0;
    /* [ext:gnu_attributes] attributes after the class's } belong to the
       type: struct A<void> {} __attribute__((deprecated)); one that sets
       the layout (aligned, packed) is not read for a template yet */
    for (SyntaxElement rest : seq.elements())
        if (rest != sole && !(rest.is(SyntaxKind::GnuAttributeSpecifier) &&
                              gnu_attributes_without_effect(rest)))
            return 0;
    return sole;
}

bool SemanticAnalysis::depends_on_parameter_from(QualifiedType t,
                                                 uint64_t from) const
{
    /* a dependent alias template-id (void_t<typename U::type>, kept by
       alias_template_specialization): it depends on what its arguments
       do, the template-parameters at from or after */
    QualifiedType inner = t;
    while (type_table[inner.unqualified()].kind == Type::Kind::Pointer ||
           type_table[inner.unqualified()].kind ==
               Type::Kind::LvalueReference ||
           type_table[inner.unqualified()].kind == Type::Kind::RvalueReference)
        inner = type_table[inner.unqualified()].operand;
    const struct Type &r = type_table[inner.unqualified()];
    /* (a function type's, as std::function<Node<T>()>'s argument: each of
       its types so, [temp.arg.explicit]/7) */
    if (r.kind == Type::Kind::Function) {
        /* [temp.deduct.type]/8: the B of noexcept(B) is deduced */
        if (r.dependent_noexcept && r.entity &&
            entity_table[r.entity].value >= from)
            return true;
        if (depends_on_parameter_from(r.operand, from))
            return true;
        CheckedSpan<const QualifiedType> p =
            type_table.parameters(inner.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++)
            if (depends_on_parameter_from(p[i], from))
                return true;
        return false;
    }
    if (r.kind == Type::Kind::Dependent && r.entity &&
        entity_table[r.entity].kind == Entity::Kind::TemplateSpecialization &&
        entity_table[r.entity].instantiation) {
        const InstantiationRecord &x =
            instantiations[entity_table[r.entity].instantiation];
        /* [temp.deduct.type]/8's TT<int>: the template-name TT is a
           template-parameter that participates in deduction, whatever
           its arguments are */
        if (template_template_parameter(
                declared_of(index_of(x.template_entity))) &&
            entity_table[x.template_entity].value >= from)
            return true;
        auto depends_on = [&](const TemplateArgument &a) {
            if (a.kind == TemplateArgument::KindT::Type)
                return depends_on_parameter_from(a.type, from);
            if (a.kind == TemplateArgument::KindT::Pack)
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
            return a.kind != TemplateArgument::KindT::Value ||
                   made_of_template_parameter(type_table, a.type, entity_table,
                                              from);
        };
        for (uint32_t i = 0; i < x.argument_count; i++) {
            const TemplateArgument &a =
                template_arguments[x.first_argument + i];
            if (a.kind != TemplateArgument::KindT::Pack) {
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

bool SemanticAnalysis::mentions_template_parameter(QualifiedType t,
                                                   EntityIndex p,
                                                   unsigned depth) const
{
    if (depth > 12)
        return true;
    const struct Type &r = type_table[t.unqualified()];
    if (r.kind == Type::Kind::Pointer ||
        r.kind == Type::Kind::LvalueReference ||
        r.kind == Type::Kind::RvalueReference || r.kind == Type::Kind::Array)
        return mentions_template_parameter(r.operand, p, depth + 1);
    if (r.kind == Type::Kind::Function) {
        if (mentions_template_parameter(r.operand, p, depth + 1))
            return true;
        CheckedSpan<const QualifiedType> parameters =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++)
            if (mentions_template_parameter(parameters[i], p, depth + 1))
                return true;
        return false;
    }
    if (r.kind != Type::Kind::Dependent || !r.entity)
        return false;
    const Entity &x = entity_table[r.entity];
    if (x.kind == Entity::Kind::DependentMember)
        return mentions_template_parameter(
            QualifiedType::make(type_index_in(x.value), cv_none), p, depth + 1);
    if (x.kind != Entity::Kind::TemplateSpecialization || !x.instantiation)
        return false;
    const InstantiationRecord &made = instantiations[x.instantiation];
    if (index_of(made.template_entity) == p)
        return true;
    for (uint32_t i = 0; i < made.argument_count; i++) {
        const TemplateArgument &a = template_arguments[made.first_argument + i];
        if (index_of(a.template_entity) == p)
            return true;
        if (a.kind == TemplateArgument::KindT::Type &&
            mentions_template_parameter(a.type, p, depth + 1))
            return true;
        if (a.kind == TemplateArgument::KindT::Pack)
            for (uint32_t k = 0; k < a.count; k++) {
                const TemplateArgument &e = pack_arguments[a.value + k];
                if (index_of(e.template_entity) == p ||
                    (e.kind == TemplateArgument::KindT::Type &&
                     mentions_template_parameter(e.type, p, depth + 1)))
                    return true;
            }
    }
    return false;
}

bool SemanticAnalysis::pack_pattern_deduces(sema::Declared e) const
{
    if (entity_table[e].kind != Entity::Kind::DependentWritten)
        return false;
    SyntaxRef pattern(NodeIndex(static_cast<uint32_t>(entity_table[e].value)));
    if (!pattern.is(SyntaxKind::TypeId))
        return false;
    /* [temp.deduct.type]/5.1, /5.2: an expansion of typename X<T>::type,
       decltype(...), or an alias template that uses one
       (std::type_identity_t<Args>...), deduces nothing */
    TokenIndex first = pattern.first_token();
    if (SyntaxElement::from_token(first).is(StandardKeyword::Typename) ||
        SyntaxElement::from_token(first).is(StandardKeyword::Decltype))
        return false;
    if (tokens[first].kind == TokenKind::Identifier) {
        uint32_t id = tokens.identifier(first);
        for (size_t i = 0; i < function_templates.size(); i++) {
            const FunctionTemplate &f = function_templates.at_index(i);
            if (!f.is_alias || f.unusable || !f.definition ||
                entity_table[f.name].name != id)
                continue;
            for (TokenIndex t = f.definition.first_token();
                 t < f.definition.end_token(); t++)
                if (SyntaxElement::from_token(t).is(
                        StandardKeyword::Typename) ||
                    SyntaxElement::from_token(t).is(StandardKeyword::Decltype))
                    return false;
        }
    }
    return true;
}

bool SemanticAnalysis::argument_deduces_parameter_from(
    const TemplateArgument &a, uint64_t from) const
{
    if (a.kind == TemplateArgument::KindT::Type)
        return deduces_parameter_from(a.type, from);
    if (a.kind == TemplateArgument::KindT::Pack) {
        if (a.count != UINT32_MAX) {
            for (uint32_t k = 0; k + 1 < a.count; k++) {
                const TemplateArgument &e = pack_arguments[a.value + k];
                if (e.kind == TemplateArgument::KindT::Pack &&
                    e.count == UINT32_MAX)
                    return false;
            }
            for (const auto &argument : pack_arguments.run(a.value, a.count))
                if (argument_deduces_parameter_from(argument, from))
                    return true;
            return false;
        }
        if (!a.template_entity)
            return false;
        Entity::Kind written = entity_table[a.template_entity].kind;
        if (written == Entity::Kind::DependentWritten)
            return pack_pattern_deduces(
                declared_of(index_of(a.template_entity)));
        if (written == Entity::Kind::DependentValue)
            return false;
        return entity_table[a.template_entity].value >= from;
    }
    if (!a.template_entity)
        return false;
    Entity::Kind kind = entity_table[a.template_entity].kind;
    /* [temp.deduct.type]/5.3: a non-type template argument in which a
       subexpression references a template parameter is a non-deduced context */
    if (kind == Entity::Kind::DependentValue ||
        kind == Entity::Kind::DependentWritten)
        return false;
    if (a.value >= from)
        return true;
    return a.kind == TemplateArgument::KindT::Value && a.type.unqualified() &&
           deduces_parameter_from(a.type, from);
}

bool SemanticAnalysis::deduces_parameter_from(QualifiedType t,
                                              uint64_t from) const
{
    const struct Type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case Type::Kind::TemplateParameter:
        return entity_table[r.entity].value >= from;
    case Type::Kind::Pointer:
    case Type::Kind::LvalueReference:
    case Type::Kind::RvalueReference:
    case Type::Kind::PackExpansion:
    case Type::Kind::Atomic:
    case Type::Kind::Complex:
    case Type::Kind::BlockPointer:
    case Type::Kind::Vector:
        return deduces_parameter_from(r.operand, from);
    case Type::Kind::Matrix:
        if ((r.entity && entity_table[r.entity].value >= from) ||
            (r.second_entity && entity_table[r.second_entity].value >= from))
            return true;
        return deduces_parameter_from(r.operand, from);
    case Type::Kind::ExtVector:
        if (r.entity && entity_table[r.entity].value >= from)
            return true;
        return deduces_parameter_from(r.operand, from);
    case Type::Kind::BitInt:
        return r.entity && entity_table[r.entity].value >= from;
    case Type::Kind::Array:
        /* [temp.deduct.type]/5.3: an array bound that is an expression
           naming a template parameter (r.bound != 0) is a non-deduced context;
           only a bound naming a non-type template parameter ([temp.deduct.type]/8's
           T[i]) participates in deduction */
        if (r.entity && !r.bound && entity_table[r.entity].value >= from)
            return true;
        return deduces_parameter_from(r.operand, from);
    case Type::Kind::PointerToMember:
        if (!r.entity &&
            deduces_parameter_from(
                QualifiedType::make(type_index_in(r.bound), cv_none), from))
            return true;
        return deduces_parameter_from(r.operand, from);
    case Type::Kind::Function: {
        if (r.dependent_noexcept && r.entity &&
            entity_table[r.entity].value >= from)
            return true;
        if (deduces_parameter_from(r.operand, from))
            return true;
        CheckedSpan<const QualifiedType> p =
            type_table.parameters(t.unqualified());
        /* [temp.deduct.type]/5.7: a function parameter pack that does not
           occur at the end of the parameter-declaration-list is non-deduced */
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            if (i + 1 < r.parameter_count &&
                type_table[p[i].unqualified()].kind ==
                    Type::Kind::PackExpansion)
                continue;
            if (deduces_parameter_from(p[i], from))
                return true;
        }
        return false;
    }
    case Type::Kind::Dependent: {
        /* [temp.deduct.type]/5.1, /5.2: a dependent member
           (typename Q::type), a type transformation (__remove_const(T)), or a
           dependent written type (decltype(...)) is a non-deduced context */
        if (!r.entity ||
            entity_table[r.entity].kind !=
                Entity::Kind::TemplateSpecialization ||
            !entity_table[r.entity].instantiation)
            return false;
        const InstantiationRecord &x =
            instantiations[entity_table[r.entity].instantiation];
        /* [temp.deduct.type]/8's TT<T>: the template template-parameter TT
           participates in deduction regardless of its arguments */
        if (template_template_parameter(
                declared_of(index_of(x.template_entity))) &&
            entity_table[x.template_entity].value >= from)
            return true;
        /* [temp.alias]/2, [temp.deduct.type]/5.1: an unexpanded alias
           template whose body uses typename or decltype is non-deduced */
        if (TemplateRef alias = template_record(
                template_name_or_none(index_of(x.template_entity)))) {
            const FunctionTemplate &f = function_templates[alias];
            if (f.is_alias && f.definition) {
                for (TokenIndex tok = f.definition.first_token();
                     tok < f.definition.end_token(); tok++)
                    if (SyntaxElement::from_token(tok).is(
                            StandardKeyword::Typename) ||
                        SyntaxElement::from_token(tok).is(
                            StandardKeyword::Decltype))
                        return false;
            }
        }
        /* [temp.deduct.type]/9: if a pack expansion is not the last template
           argument, the entire template argument list is non-deduced */
        for (uint32_t i = 0; i + 1 < x.argument_count; i++) {
            const TemplateArgument &a =
                template_arguments[x.first_argument + i];
            if (a.kind == TemplateArgument::KindT::Pack &&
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
AnalysisResult SemanticAnalysis::template_type(SyntaxRef id, sema::Scope scope,
                                               bool qualified, TypeIndex &type,
                                               Optional<Qualifiers &> cv)
{
    SyntaxElement template_name = id.simple_template_id().template_name();
    if (!template_name)
        return not_supported_because(id, "temp.names",
                                     "a template-id with no template-name");
    uint32_t name = tokens.identifier(template_name.token());
    LookupResult x;
    if (qualified)
        x = lookup_qualified(scope, name, LookupFilter::Any);
    else
        x = lookup_unqualified(name, LookupFilter::Any);
    Optional<sema::Declared> named = x.entity;
    if (!named)
        named = x.unknown_entity;
    bool injected = qualified && !in_destructor_name && named &&
                    !scope.is_global() &&
                    !is_namespace(declared_or_none(scope)) &&
                    entity_table[scope].kind == Entity::Kind::ClassType &&
                    entity_table[scope].name == name &&
                    entity_table[named].kind == Entity::Kind::ClassType &&
                    entity_table[named].name == name;
    if (injected && injected_template_id == InjectedTemplateId::Typename) {
        size_t length = 0;
        const char *spelled = identifier_text(name, &length);
        std::array<char, 128> text{};
        for (size_t i = 0; i < length && i + 1 < text.size(); i++)
            text[i] = spelled[i];
        VTRY(ext,
             extension_used(DiagnosticId::SemaInjectedClassNameAfterTypename,
                            template_name.token(), text.data()));
    }
    /* (not in a nested-name-specifier, C::template C<int>::m: /2 is for "a
       lookup in which function names are not ignored", and a name before ::
       is looked up ignoring them, [basic.lookup.qual]/1) */
    if (injected && injected_template_id == InjectedTemplateId::Constructor &&
        !nested_template_id)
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
    if (qualified && named && !scope.is_global() &&
        !is_namespace(declared_or_none(scope)) &&
        entity_table[scope].kind == Entity::Kind::ClassType) {
        VTRY(allowed, member_access_allowed(template_name.token(),
                                            named.value(), scope.as_class()));
    }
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
    TemplateRef ct = class_template_of(named);
    if (!ct) {
        TemplateRef at = alias_template_of(named);
        if (at) {
            used(template_name.token(), function_templates[at].entity);
            return alias_template_type(id, at, type, cv);
        }
        /* [temp.names]: a variable template's template-id is no type */
        if (named && !x.ambiguous && variable_template_of(named))
            return ill_formed_at_token(template_name.token(),
                                       "a variable template's name where a "
                                       "type is required",
                                       "temp.names");
        /* [dcl.type.simple]/1: a type-name is a class-name (a class
           template's simple-template-id) or a typedef-name (an alias
           template's, [temp.alias]/2); a function template's is neither */
        if (named && !x.ambiguous &&
            (function_template_of(named) || member_templates_of(named)) &&
            after_typename(template_name.token()))
            return ill_formed_at_token(template_name.token(),
                                       "a function template's name where a "
                                       "type is required",
                                       "temp.names");
        AnalysisResult refused = not_supported(id, "temp.names");
        template_name_detail(template_name.token(), x, named);
        return refused;
    }
    used(template_name.token(), function_templates[ct].entity);
    OwnedArray<TemplateArgument> arguments;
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
        type = dependent_specialization(
            template_name_of(function_templates[ct].entity), arguments);
        return AnalysisResult::WellFormed;
    }
    /* [temp.names]/8: "When the template-name of a simple-template-id
       names a constrained non-function template ... the constraints of
       that template shall be satisfied" ([temp.constr.decl]/3: its
       requires-clause) */
    if (template_head_constrained(function_templates[ct].declaration)) {
        bool satisfied = true;
        VTRY(s, template_constraints_satisfied(ct, arguments, satisfied));
        if (!satisfied && substituting)
            return AnalysisResult::IllFormed;
        if (!satisfied)
            return ill_formed(id,
                              "the template's constraints are not satisfied",
                              "temp.names");
    }
    Optional<sema::Declared> c;
    VTRY(r, instantiate_class(id, ct, &arguments[0], arguments.size(), c,
                              !(qualified && explicit_instantiating)));
    type = entity_table[c].type.unqualified();
    return AnalysisResult::WellFormed;
}

/* the record (index plus one) of the template template-parameter whose
   argument the unqualified template-name of the simple-template-id id
   names now, when it has default template-arguments of its own
   ([temp.param]/17); else 0 */
TemplateRef SemanticAnalysis::bound_template_template_of(SyntaxRef id) const
{
    SyntaxElement first = first_element(id.elements());
    while (!first.is_token() && first.size() == 1)
        first = first_element(first.elements());
    if (!first.is_token() ||
        tokens[first.token()].kind != TokenKind::Identifier)
        return 0;
    uint32_t name = tokens.identifier(first.token());
    bound_templates_by_name.update(
        bound_template_templates,
        [](const BoundTemplateTemplate &b) { return b.name; });
    if (!bound_templates_by_name.first(name))
        return 0;
    LookupResult x = lookup_unqualified(name, LookupFilter::Any);
    Optional<sema::Declared> named = x.entity;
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
        const BoundTemplateTemplate &b = bound_template_templates[i - 1];
        if (b.target != named)
            continue;
        uint32_t record = entity_table[b.parameter].template_record.number();
        if (!record)
            continue;
        const FunctionTemplate &formal =
            function_templates[TemplateRef::from_number(record)];
        if (id.first_token() < formal.declaration.first_token() ||
            id.first_token() >= formal.declaration.end_token())
            continue;
        for (const auto &parameter_node : template_parameter_nodes.run(
                 formal.first_parameter, formal.parameter_count)) {
            TemplateParameterParts form;
            if (template_parameter_form(parameter_node, form) &&
                form.has_default)
                found = record;
        }
    }
    return TemplateRef::from_number(found);
}

/* a pack's element of unknown count: the pattern of a pack expansion as
   its dependent written type */
SemanticAnalysis::TemplateArgument
SemanticAnalysis::dependent_pack_element(SyntaxElement pattern)
{
    TemplateArgument v;
    v.kind = TemplateArgument::KindT::Pack;
    v.type = QualifiedType::make(dependent_written_type(pattern), cv_none);
    v.template_entity =
        declared_or_none(type_table[v.type.unqualified()].entity);
    v.value = UINT32_MAX;
    v.count = UINT32_MAX;
    /* the pattern analysed as a type of its own, when it is one: the pack
       it names is then a template parameter in it */
    if (pattern.is(SyntaxKind::TypeId) &&
        structured_pack_pattern(declared_of(index_of(v.template_entity))) ==
            QualifiedType{}) {
        size_t unsupported_before = unsupported.size();
        SubstitutionMark mark = mark_substitution();
        QualifiedType structured;
        AnalysisResult r = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressedIf hush(diagnostics, true);
            FlagSet pack(pack_declarator, true);
            r = type_id(TypeId(pattern)).into(structured);
        }
        if (r == AnalysisResult::WellFormed && structured.unqualified() &&
            (type_table[structured.unqualified()].kind !=
                 Type::Kind::Dependent ||
             entity_table[type_table[structured.unqualified()].entity].kind ==
                 Entity::Kind::TemplateSpecialization)) {
            pack_pattern_types.append({.written = index_of(v.template_entity),
                                       .structured = structured});
        } else {
            /* [temp.deduct.type]/5.1: a nested-name-specifier names no
               deducible parameter */
            if (r == AnalysisResult::WellFormed && structured.unqualified() &&
                type_table[structured.unqualified()].kind ==
                    Type::Kind::Dependent &&
                entity_table[type_table[structured.unqualified()].entity]
                        .kind == Entity::Kind::DependentMember)
                non_deduced_pack_patterns.append(
                    declared_of(index_of(v.template_entity)));
            unsupported.resize(unsupported_before);
            (void)undo_substitution(mark);
        }
    }
    return v;
}

QualifiedType
SemanticAnalysis::structured_pack_pattern(sema::Declared written) const
{
    for (const PackPatternType &p : pack_pattern_types)
        if (p.written == written.index())
            return p.structured;
    return QualifiedType{};
}

/*
 * [temp.names]/1: a simple-template-id's template-arguments for the class
 * template function_templates[ct], in order, then [temp.arg]/4's
 * defaults for those not given.
 */
AnalysisResult
SemanticAnalysis::template_id_arguments(SyntaxRef id, TemplateRef ct,
                                        OwnedArray<TemplateArgument> &arguments)
{
    /* [temp.class.spec]/8: the checks of a specialized argument apply to
       the list partial_arguments was raised for, not to a template-id in
       one of its arguments */
    ScopedValue taken(partial_arguments_taken);
    ScopedValue specialized(specialized_arguments,
                            partial_arguments > partial_arguments_taken);
    partial_arguments_taken = partial_arguments;
    return template_id_arguments_scoped(id, ct, arguments);
}

AnalysisResult SemanticAnalysis::template_id_arguments_scoped(
    SyntaxRef id, TemplateRef ct, OwnedArray<TemplateArgument> &arguments)
{
    /* (taken by this template-id alone, not the ones in its arguments) */
    Optional<OwnedArray<bool> &> failed = failed_arguments;
    failed_arguments = none_value;
    bool any_failed = false;
    /* [temp.param]/17: a template-id naming the argument of a template
       template-parameter that has defaults takes them */
    TemplateRef formal = bound_template_template_of(id);
    if (formal && function_templates[formal].parameter_count ==
                      function_templates[ct].parameter_count)
        ct = formal;
    const FunctionTemplate ft = function_templates[ct];
    uint32_t count = ft.parameter_count;
    /* [temp.inst]/2: a specialization named in a template-argument-list
       (And<B, E<U...>>::value in a nested-name-specifier, or
       conditional_t<B, E<T>, F> in a base-clause) is only named; a
       nested-name-specifier inside an argument raises require_complete_class
       for its own class */
    nested_template_id = false;
    ScopedValue<uint32_t> complete(require_complete_class, 0);
    /* [temp.arg]/1: "When the parameter declared by the template is a
       template parameter pack, it will correspond to zero or more
       template-arguments": the last parameter's, the arguments from its
       position on */
    uint32_t pack = count;
    if (count && template_parameter_is_pack(ft.first_parameter + count - 1))
        pack = count - 1;
    OwnedArray<TemplateArgument> elements;
    OwnedArray<SyntaxElement> written;
    OwnedArray<bool> expansion;
    uint32_t arg_start = 2;
    if (id.size() > 2 &&
        first_element(id.elements()).is(SyntaxKind::NestedNameSpecifier))
        arg_start = 3;
    OwnedArray<SyntaxElement> angled;
    between_angles(id, angled, arg_start);
    for (SyntaxElement part : angled) {
        if (part.is(PreprocessingOpOrPunc::Ellipsis)) {
            if (written.empty() || expansion.back())
                return not_supported_because(
                    id, "temp.variadic",
                    "a misplaced ellipsis in a template argument list");
            expansion.back() = true;
            continue;
        }
        if (part.is(SyntaxKind::TemplateArgumentList)) {
            if (!expansion_list(part, written, expansion))
                return not_supported_because(id, "temp.variadic",
                                             "a template argument list whose "
                                             "expansions cannot be listed");
        } else {
            written.append(part);
            expansion.append(false);
        }
    }
    /* a type-id that ends in the ellipsis: its pattern the type-id before
       it */
    for (size_t w = 0; w < written.size(); w++)
        if (written[w].is(SyntaxKind::TypeId) && written[w].size() == 2 &&
            last_element(written[w].elements())
                .is(PreprocessingOpOrPunc::Ellipsis)) {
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
                TokenIndex first = first_token(a);
                TokenIndex end = first + 1;
                if (!a.is_token())
                    end = a.end_token();
                if (end > first + 1 && SyntaxElement::from_token(end - 1).is(
                                           PreprocessingOpOrPunc::Ellipsis))
                    end--;
                /* a partial specialization's own pack, In... (its
                   pattern the pack's name alone): the rest of the
                   primary's pack, deduced when it is matched
                   (matching_specialization) */
                uint32_t own = 0;
                if (end == first + 1 &&
                    tokens[first].kind == TokenKind::Identifier)
                    own = own_pack_parameter(tokens.identifier(first));
                if (own) {
                    if (arguments.size() < pack) {
                        if (w + 1 != written.size())
                            return not_supported_because(
                                id, "temp.variadic",
                                "an own pack expansion with arguments missing "
                                "before the pack");
                        TemplateArgument v;
                        v.kind = TemplateArgument::KindT::Pack;
                        v.template_entity =
                            template_parameter_entities[own - 1];
                        v.value =
                            entity_table[index_of(v.template_entity)].value;
                        v.count = UINT32_MAX;
                        arguments.append(make_pack({&v, 1}));
                        return AnalysisResult::WellFormed;
                    }
                    if (pack >= count)
                        return not_supported_because(
                            id, "temp.variadic",
                            "an own pack expansion with arguments missing "
                            "before the pack");
                    TemplateArgument v;
                    v.kind = TemplateArgument::KindT::Pack;
                    v.template_entity = template_parameter_entities[own - 1];
                    v.value = entity_table[index_of(v.template_entity)].value;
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
                Optional<sema::Declared> bound_pattern;
                if (end == first + 1 &&
                    tokens[first].kind == TokenKind::Identifier)
                    bound_pattern = lookup_unqualified(tokens.identifier(first),
                                                       LookupFilter::Any)
                                        .entity;
                if (bound_pattern &&
                    entity_table[bound_pattern].kind ==
                        Entity::Kind::DependentWritten &&
                    pack < count && arguments.size() >= pack) {
                    TemplateArgument v;
                    v.kind = TemplateArgument::KindT::Pack;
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
                    OwnedArray<QualifiedType> types;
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
                    for (QualifiedType t : types) {
                        size_t position = arguments.size();
                        position = std::min<size_t>(position, pack);
                        if (position >= count ||
                            entity_table[template_parameter_entities
                                             [ft.first_parameter + position]]
                                    .kind != Entity::Kind::TypedefName)
                            return not_supported_because(
                                id, "temp.arg",
                                "a type of __builtin_dedup_pack with no type "
                                "template parameter for it");
                        TemplateArgument v;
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
                    /* [temp.variadic]/7: a dependent expansion may cover
                       the parameters before the pack too (a deduction
                       guide's D<all_t<Vs>...> for D<F, Vs...>): clang
                       accepts it; they stay unset, and the element stands
                       for the expansion until the guide is used */
                    if (own_pattern && !a.is_token() && pack < count)
                        while (arguments.size() < pack)
                            arguments.append(TemplateArgument());
                    if (!own_pattern || a.is_token() || pack >= count)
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
                auto position = arguments.size();
                common::keep_min(position, pack);
                /* too many: clang's "too many template arguments" */
                if (position >= count) {
                    /* [temp.deduct]/8: the arguments a pack expansion gives
                       a template that takes fewer fail the substitution
                       (Mp11's mp_valid); written ones are an error */
                    if (substituting && expansion[w])
                        return AnalysisResult::IllFormed;
                    return not_supported_because(id, "temp.arg",
                                                 "more template arguments than "
                                                 "the template has parameters");
                }
                TemplateArgument v;
                AnalysisResult r = AnalysisResult::WellFormed;
                SubstitutionMark mark = mark_substitution();
                if (failed && mentions_invalid_parameter(a))
                    r = AnalysisResult::IllFormed;
                else {
                    ExpansionScope scope(*this, expansion[w], k, true);
                    uint32_t pack_element = 0;
                    if (position == pack)
                        pack_element = elements.size();
                    r = template_argument_for(
                        id, ct, position, a, arguments.data(), v, pack_element);
                }
                if (failed && r == AnalysisResult::IllFormed &&
                    position < pack && undo_substitution(mark)) {
                    /* [temp.constr.atomic]/3: this one only */
                    while (failed->size() < count)
                        failed->append(false);
                    (*failed)[position] = true;
                    any_failed = true;
                    v = TemplateArgument();
                    r = AnalysisResult::WellFormed;
                }
                if (r != AnalysisResult::WellFormed)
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
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < count; i++)
        set.append(i < arguments.size() || i == pack);
    if (any_failed && arguments.size() < count)
        return not_supported_because(id, "temp.constr.atomic",
                                     "an argument that failed to substitute "
                                     "before a defaulted one");
    while (arguments.size() < count)
        arguments.append(TemplateArgument());
    if (pack < count)
        arguments[pack] = make_pack({elements.data(), elements.size()});
    /* a default the arguments make ill-formed: [impl.clang] clang reports it at
       the default, "in instantiation of default argument" the use; neither
       declaration is judged */
    AnalysisResult r = default_template_arguments(id, ct, arguments, set);
    if (r == AnalysisResult::IllFormed) {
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
uint32_t SemanticAnalysis::own_pack_parameter(uint32_t name) const
{
    for (sema::Scope s = current_scope;; s = s.parent()) {
        Optional<sema::Declared> e = s.bound(name);
        if (e) {
            /* the last slot holding e that is a pack's */
            uint32_t found = 0;
            for (uint32_t k = first_parameter_slot(index_of(e)); k;
                 k = parameter_slot_next[k - 1])
                if (k > found && template_parameter_is_pack(k - 1))
                    found = k;
            return found;
        }
        if (s.is_global())
            return 0;
    }
}

static TokenIndex default_argument_start(SyntaxElement e)
{
    if (e.is_token())
        return e.token();
    return e.first_token();
}

/* the position of the parameter among template_parameter_entities[first ..
   + count) that the token at names by itself (not as a member after "::",
   "." or "->"), count when it names none */
uint32_t SemanticAnalysis::parameter_position_named(TokenIndex at,
                                                    uint32_t first,
                                                    uint32_t count) const
{
    if (tokens[at].kind != TokenKind::Identifier)
        return count;
    if (at > 0 && tokens[at - 1].kind == TokenKind::OperatorOrPunctuator) {
        PreprocessingOpOrPunc op =
            preprocessing_op_or_punc_primary(tokens[at - 1].op_or_punc);
        if (op == PreprocessingOpOrPunc::ColonColon ||
            op == PreprocessingOpOrPunc::Dot ||
            op == PreprocessingOpOrPunc::Arrow)
            return count;
    }
    uint32_t name = tokens.identifier(at);
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(first, count)))
        if (entity_table[parameter].name == name)
            return i;
    return count;
}

/* [temp.over.link]/5: whether two non-type template-parameters, of the
   heads template_parameter_entities[first ..] and [other_first ..], are
   written with the same tokens up to their default template-argument, each
   head's own parameter names standing for the other's at the same position
   ([temp.over.link]/6: the names do not matter), naming a type that depends
   on template parameters */
bool SemanticAnalysis::same_dependent_parameter_type(SyntaxRef a, SyntaxRef b,
                                                     uint32_t first,
                                                     uint32_t other_first,
                                                     uint32_t count)
{
    TemplateParameterParts x, y;
    if (!template_parameter_form(a, x) || !template_parameter_form(b, y))
        return false;
    TokenIndex ea = a.end_token(), eb = b.end_token();
    /* (the default-argument follows the "=") */
    if (x.has_default)
        ea = default_argument_start(x.default_argument) - 1;
    if (y.has_default)
        eb = default_argument_start(y.default_argument) - 1;
    /* (each parameter's own name is optional: not compared) */
    TokenIndex p = a.first_token(), q = b.first_token();
    for (;;) {
        if (x.named && p < ea && p == x.id)
            p = p + 1;
        if (y.named && q < eb && q == y.id)
            q = q + 1;
        if (!(p < ea) || !(q < eb))
            break;
        uint32_t k = parameter_position_named(p, first, count);
        if (k != parameter_position_named(q, other_first, count))
            return false;
        if (k == count && !same_token_spelling(p, q))
            return false;
        p = p + 1;
        q = q + 1;
    }
    if (p < ea || q < eb)
        return false;
    return ea > a.first_token();
}

/*
 * [temp.over.link]/7: whether f is equivalent to the template declared by
 * n, whose template-parameters are template_parameter_entities[first ..
 * + count) and whose function type is type: the same template-head and
 * requires-clauses, and the function types the same once each of f's
 * parameters is the other's.
 */
bool SemanticAnalysis::equivalent_template(const FunctionTemplate &f,
                                           SyntaxRef n, uint32_t first,
                                           uint32_t count, QualifiedType type,
                                           bool signature_only)
{
    if (f.parameter_count != count ||
        (!signature_only &&
         (!same_template_parameters(first, f.first_parameter, count) ||
          !same_constraints(f.declaration, n))))
        return false;
    /* two definitions: [impl.clang] clang reports a redefinition; analysis
       does not claim it for a non-type parameter (a refusal holds the name) */
    bool both_defined =
        f.definition && n.size() &&
        last_element(n.elements()).is(SyntaxKind::FunctionDefinition);
    /* [temp.over.link]: two function template definitions with dependent
       return types (e.g. enable_if<cond1, R>::type vs enable_if<cond2, R>::type)
       are distinct SFINAE overloads, not redefinitions */
    if (both_defined) {
        const struct Type &ft = type_table[type.unqualified()];
        if (ft.kind == Type::Kind::Function &&
            type_table[ft.operand.unqualified()].kind == Type::Kind::Dependent)
            return false;
    }
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    for (uint32_t i = 0; i < count; i++) {
        values.append(TemplateArgument());
        set.append(false);
    }
    if (!deduce_type(entity_table[f.entity].type, type, values, set, true))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        Optional<sema::Declared> pe = template_parameter_entities[first + i];
        if (!set[i])
            continue;
        if (entity_table[pe].kind == Entity::Kind::TemplateEntity &&
            !template_parameter_is_pack(first + i)) {
            /* a template template-parameter: f's names n's own */
            if (values[i].kind != TemplateArgument::KindT::TemplateName ||
                values[i].value != index_of(pe).index())
                return false;
        } else if (template_parameter_is_pack(first + i)) {
            if (values[i].kind == TemplateArgument::KindT::Type) {
                if (entity_table[pe].kind != Entity::Kind::TypedefName ||
                    !(values[i].type == entity_table[pe].type))
                    return false;
            } else {
                if (values[i].kind != TemplateArgument::KindT::Pack ||
                    values[i].count != 1)
                    return false;
                const TemplateArgument &el = pack_arguments[values[i].value];
                if (el.kind != TemplateArgument::KindT::Pack ||
                    el.count != UINT32_MAX ||
                    index_of(el.template_entity) != index_of(pe))
                    return false;
            }
        } else if ((f.friend_class || friend_allowed || !both_defined) &&
                   entity_table[pe].kind != Entity::Kind::TypedefName &&
                   values[i].kind == TemplateArgument::KindT::Value &&
                   values[i].template_entity) {
            /* a friend template's non-type parameter: the argument is the
               parameter itself, value-dependent (elsewhere the equivalence
               of such templates is not claimed) */
            if (index_of(values[i].template_entity) != index_of(pe))
                return false;
        } else if (entity_table[pe].kind != Entity::Kind::TypedefName ||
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
AnalysisResult
SemanticAnalysis::merge_template_defaults(SyntaxRef n, uint32_t old_first,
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
    return AnalysisResult::WellFormed;
}

/*
 * [temp.arg.template]/4 (P0522): a template template-parameter TT<T> matches
 * a template with more parameters when those are defaulted; TT<T> names the
 * specialization whose remaining arguments are the defaults, substituted
 * with the arguments before them ([temp.param]/12)
 */
SemanticAnalysis::DefaultsMatch
SemanticAnalysis::trailing_arguments_are_defaults(sema::Class c, uint32_t given)
{
    TemplateRef ct = entity_table[specialized_template(c)].template_record;
    if (!ct)
        return DefaultsMatch::Unknown;
    const FunctionTemplate t = function_templates[ct];
    uint32_t count = specialization_argument_count(c);
    if (count != t.parameter_count || given > count)
        return DefaultsMatch::Unknown;
    OwnedArray<TemplateArgument> arguments;
    OwnedArray<bool> set;
    for (auto [i, parameter_node] :
         enumerate(template_parameter_nodes.run(t.first_parameter, count))) {
        TemplateParameterParts form;
        if (i >= given && (!template_parameter_form(parameter_node, form) ||
                           !form.has_default))
            return DefaultsMatch::No;
        arguments.append(specialization_template_argument(c, i));
        set.append(i < given);
    }
    size_t unsupported_before = unsupported.size();
    AnalysisResult r{};
    {
        DiagnosticsSuppressedIf hush(diagnostics, true);
        substituting++;
        r = default_template_arguments(SyntaxRef(), ct, arguments, set);
        substituting--;
    }
    unsupported.resize(unsupported_before);
    if (r != AnalysisResult::WellFormed)
        return DefaultsMatch::Unknown;
    for (uint32_t i = given; i < count; i++)
        if (!(arguments[i] == specialization_template_argument(c, i)))
            return DefaultsMatch::No;
    return DefaultsMatch::Yes;
}

bool SemanticAnalysis::same_template_parameters(uint32_t first,
                                                uint32_t other_first,
                                                uint32_t count,
                                                bool inner_defaults)
{
    for (uint32_t i = 0; i < count; i++) {
        const Entity &a = entity_table[template_parameter_entities[first + i]];
        const Entity &b =
            entity_table[template_parameter_entities[other_first + i]];
        if (a.kind != b.kind || template_parameter_is_pack(first + i) !=
                                    template_parameter_is_pack(other_first + i))
            return false;
        /* (a non-type parameter's type: the same, or each list's type
           parameter at the same position, template<class T, T...>) */
        if (a.kind == Entity::Kind::None && !(a.type == b.type)) {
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
        if (a.kind == Entity::Kind::TemplateEntity) {
            /* template template-parameters: their own parameters */
            const FunctionTemplate x = function_templates[a.template_record];
            const FunctionTemplate y = function_templates[b.template_record];
            if (x.parameter_count != y.parameter_count ||
                !same_template_parameters(x.first_parameter, y.first_parameter,
                                          x.parameter_count, inner_defaults))
                return false;
            /* ([temp.param]/17: a default of an inner parameter that the
               other head does not repeat is not judged) */
            for (uint32_t k = 0; inner_defaults && k < x.parameter_count; k++) {
                TemplateParameterParts p, q;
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
SemanticAnalysis::FunctionTemplate
SemanticAnalysis::new_template(uint32_t name, sema::Scope outer, SyntaxRef n,
                               uint32_t index, uint32_t first, uint32_t count)
{
    /* the declaration's analysis may have instantiated templates, whose
       records came since index was taken ([temp.inst]/2): the record, and
       with it the parameters, go at the end */
    if (index != function_templates.size()) {
        index = function_templates.size();
        for (auto &parameter : template_parameter_entities.run(first, count)) {
            Optional<sema::Declared> e = parameter;
            if (entity_table[e].kind != Entity::Kind::TemplateEntity)
                entity_table[e].template_record = TemplateRef::at(index);
        }
    }
    sema::Declared t = new_entity(Entity::Kind::TemplateEntity, name, outer);
    entity_table[t].template_record = TemplateRef::at(index);
    entity_table[t].linkage_of_name = Entity::Linkage::External;
    if (outer.within_unnamed_namespace())
        entity_table[t].linkage_of_name = Entity::Linkage::Internal;
    entity_table.add_declaration(t, n);
    FunctionTemplate record;
    record.entity = t.index();
    record.declaration = n;
    record.first_parameter = first;
    record.parameter_count = count;
    return record;
}

/* the template's name in outer, held by an entity of its own
   (held_by_template), and its record kept */
void SemanticAnalysis::hold_template_name(FunctionTemplate &record,
                                          uint32_t name, sema::Scope outer)
{
    sema::Declared held = new_held_name(name, outer);
    entity_table[held].held_by_template = true;
    entity_table.bind(outer, name, held);
    record.name = held.index();
    new_template(record);
}

/* the number of a simple-declaration's leading attribute-specifier-seqs
   and gnu-attribute-specifiers whose attributes change nothing vcc
   generates */
uint32_t
SemanticAnalysis::attributes_without_effect_before(SyntaxRef declaration) const
{
    uint32_t k = 0;
    for (SyntaxElement part : declaration.elements()) {
        if (!class_head_attributes_without_effect(part))
            break;
        k++;
    }
    return k;
}

/* [temp.variadic]/7: whether each of the tokens [first, end) that is the
   pack's name is within the pattern of a pack expansion: an ellipsis
   follows it that ends the template argument or parenthesized element it
   is in, or one enclosing it (A..., tuple<A>&..., x<y<A::v>...>), not a
   sibling's (res<A, B...>) */
bool SemanticAnalysis::pack_only_expanded(uint32_t name, TokenIndex first,
                                          TokenIndex end) const
{
    auto is = [&](TokenIndex t, PreprocessingOpOrPunc op) {
        return SyntaxElement::from_token(t).is(op);
    };
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier ||
            tokens.identifier(t) != name)
            continue;
        /* sizeof...(A) names the pack and expands it ([expr.sizeof]/5) */
        if (t >= first + 3 && t + 1 < end &&
            tokens[t - 3].kind == TokenKind::Keyword &&
            syntax_parser.keyword_of(tokens[t - 3]) ==
                StandardKeyword::Sizeof &&
            is(t - 2, PreprocessingOpOrPunc::Ellipsis) &&
            is(t - 1, PreprocessingOpOrPunc::LeftParenthesis) &&
            is(t + 1, PreprocessingOpOrPunc::RightParenthesis))
            continue;
        /* depth of brackets from the name's; level the element the scan
           is in, sibling once a comma passed into the next element */
        int depth = 0, level = 0;
        bool sibling = false, expanded = false;
        for (TokenIndex u = t + 1; u < end && !expanded; u++) {
            if (is(u, PreprocessingOpOrPunc::Less) ||
                is(u, PreprocessingOpOrPunc::LeftParenthesis) ||
                is(u, PreprocessingOpOrPunc::LeftBracket))
                depth++;
            else if (is(u, PreprocessingOpOrPunc::Greater) ||
                     is(u, PreprocessingOpOrPunc::RightParenthesis) ||
                     is(u, PreprocessingOpOrPunc::RightBracket))
                depth--;
            else if (is(u, PreprocessingOpOrPunc::GreaterGreater))
                depth -= 2;
            else if (is(u, PreprocessingOpOrPunc::Comma) && depth == level)
                sibling = true;
            else if (is(u, PreprocessingOpOrPunc::Ellipsis) && depth == level &&
                     !sibling)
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
