/*
 * using-declaration.cpp: [namespace.udecl] The using declaration.
 *
 *     using-declaration:
 *         using using-declarator-list ;
 *
 *     using-declarator-list:
 *         using-declarator ..._opt
 *         using-declarator-list , using-declarator ..._opt
 *
 * [ext:clang_using_declarator_attributes] clang accepts attributes after
 * a using-declarator.
 *
 * [namespace.udecl]/1: "the unqualified-id is declared in the declarative
 * region in which the using-declaration appears as a synonym for each
 * declaration introduced by the using-declarator": the name gets the kind
 * the qualified lookup finds.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [namespace.udecl]/1: "Each using-declarator in a using-declaration
 * introduces a set of declarations into the declarative region in which
 * the using-declaration appears.  The set of declarations introduced by
 * the using-declarator is found by performing qualified name lookup
 * ([basic.lookup.qual], [class.member.lookup]) for the name in the
 * using-declarator, excluding functions that are hidden as described
 * below."  /2: "Every using-declaration is a declaration and a
 * member-declaration and can therefore be used in a class definition."
 */
AnalysisResult SemanticAnalysis::using_declaration(UsingDeclaration n)
{
    /* the using-declarators, the attributes after each (clang's
       extension) and the commas: of the using-declaration, or of its
       using-declarator-list.  Of the attributes only GNU's are kept: the
       standard's and a vendor's [[ ]] ones change nothing here
       ([dcl.attr.grammar]/6: an unrecognized attribute is ignored) */
    /* (a using-declarator naming operator new or delete is analysed too:
       what it brings was counted where declared) */
    const SyntaxRef written = n;
    /* [ext:clang_access_declarations] a using-declarator alone, C++03's
       access declaration (C++03 11.3/1, parsed before
       C++11 only): the using-declaration's meaning, deprecated */
    if (!first_element(n.elements()).is(StandardKeyword::Using)) {
        VTRY(r, extension_used(DiagnosticId::SemaDeprecatedAccessDeclaration,
                               written.first_token(), ""));
    }
    bool names_allocation = false;
    for (TokenIndex t = written.first_token(); t + 1 < written.end_token();
         t = t + 1) {
        if (tokens[t].kind != TokenKind::Keyword ||
            syntax_parser.keyword_of(tokens[t]) != StandardKeyword::Operator)
            continue;
        const Token &next = tokens[t + 1];
        if (next.kind == TokenKind::Keyword &&
            (syntax_parser.keyword_of(next) == StandardKeyword::New ||
             syntax_parser.keyword_of(next) == StandardKeyword::Delete))
            names_allocation = true;
    }
    AnalysedAllocation counted(allocation_declarations_analysed,
                               names_allocation);
    OwnedArray<SyntaxElement> items;
    auto append = [&items](SyntaxElement c) {
        if (c.is(SyntaxKind::AttributeSpecifierSeq)) {
            for (auto each : c.elements())
                if (each.is(SyntaxKind::GnuAttributeSpecifier))
                    items.append(each);
        } else if (!c.is(SyntaxKind::AttributeSpecifier)) {
            items.append(c);
        }
    };
    for (auto c : n.elements()) {
        if (c.is(SyntaxKind::UsingDeclaratorList)) {
            for (auto child : c.elements())
                append(child);
        } else if (!c.is_token()) {
            append(c);
        }
    }
    AnalysisResult result = AnalysisResult::WellFormed;
    bool any = false;
    for (size_t i = 0; i < items.size(); i++) {
        SyntaxElement d = items[i];
        if (d.is(SyntaxKind::UsingDeclarator)) {
            GnuAttributeSet g;
            for (size_t k = i + 1;
                 k < items.size() &&
                 items[k].is(SyntaxKind::GnuAttributeSpecifier);
                 k++) {
                AnalysisResult r = gnu_attribute_specifier(items[k], g);
                if (r != AnalysisResult::WellFormed)
                    return worse(result, r);
            }
            if ((g.gnu_flags.without(GnuFlag::UsingIfExists |
                                     GnuFlag::DefaultVisibility)) ||
                g.aligned || g.section)
                return worse(result, not_supported_because(
                                         n, "namespace.udecl",
                                         "a using-declaration attribute other "
                                         "than using_if_exists"));
            size_t after = i + 1;
            while (after < items.size() &&
                   items[after].is(SyntaxKind::GnuAttributeSpecifier))
                after++;
            if (after < items.size() &&
                items[after].is(PreprocessingOpOrPunc::Ellipsis))
                result = worse(result,
                               using_declarator_pack(
                                   d, g.gnu_flags.has(GnuFlag::UsingIfExists)));
            else
                result = worse(result,
                               using_declarator(
                                   d, g.gnu_flags.has(GnuFlag::UsingIfExists)));
            any = true;
        } else if (d.is(SyntaxKind::GnuAttributeSpecifier) ||
                   d.is(PreprocessingOpOrPunc::Ellipsis)) {
            continue; /* the using-declarator's before it */
        } else if (!d.is(PreprocessingOpOrPunc::Comma)) {
            /* a pack expansion */
            result = worse(
                result, not_supported_because(
                            n, "temp.variadic",
                            "an unexpected part in a using-declarator-list"));
        }
    }
    if (!any)
        result = worse(result, not_supported_because(
                                   n, "namespace.udecl",
                                   "a using-declaration with no declarator"));
    return result;
}

/*
 * [temp.variadic]/5: "In a using-declaration; the pattern is a
 * using-declarator", /7: "The instantiation of a pack expansion ... produces
 * a list E1, ..., EN": the using-declarator, once with each element of the
 * packs it names (`using Ts::operator()...;`).  In a template's own
 * definition the packs are not known.
 */
AnalysisResult SemanticAnalysis::using_declarator_pack(UsingDeclarator n,
                                                       bool if_exists)
{
    uint32_t count = 0;
    if (!expansion_count(n.first_token(), n.end_token(), count))
        return not_supported_because(
            n, "temp.variadic",
            "a using pack whose expansion count is unknown");
    AnalysisResult result = AnalysisResult::WellFormed;
    for (uint32_t e = 0; e < count; e++) {
        ExpansionScope scope(*this, true, e);
        result = worse(result, using_declarator(n, if_exists));
        if (result != AnalysisResult::WellFormed)
            break;
    }
    return result;
}

/*
 * [namespace.udecl]/1: "the set of declarations introduced by the
 * using-declarator"; /15 (C++20 /14): a derived class's functions hide the
 * base's with their signature.  The chain of a class's name ends with the
 * functions of the base its first using-declaration named, which the
 * base's own chain shares; another base's functions cannot follow them
 * without changing the first base's chain.  The class's chain then links a
 * copy of each function a using-declaration introduced (using_shadow_of),
 * which overload_set takes for the function itself.  Two functions of
 * different bases with one signature conflict ([namespace.udecl]/14: the
 * program is ill-formed); virtual functions, member function templates and
 * the special members have no rules here.
 */
AnalysisResult SemanticAnalysis::using_join_chains(UsingDeclarator n,
                                                   TokenIndex t, sema::Scope c,
                                                   uint32_t name,
                                                   sema::Function head,
                                                   sema::Function e)
{
    /* (the member function templates of a function's name are carried by
       the copy of it: one base's, with no templates among the class's own
       or another base's: Boost.Cobalt's await_transform) */
    Optional<sema::Declared> template_holder;
    bool one_holder = true;
    auto plain = [&](sema::Declared f) {
        const Entity &x = entity_table[f];
        if (x.kind == Entity::Kind::Function && x.details().member_templates &&
            !x.conversion_function &&
            x.special == Entity::SpecialMember::None) {
            if (x.enclosing == c ||
                (template_holder &&
                 entity_table[template_holder.value()]
                         .details()
                         .member_templates != x.details().member_templates))
                one_holder = false;
            template_holder = f;
            return one_holder;
        }
        return x.kind == Entity::Kind::Function && !x.conversion_function &&
               x.special == Entity::SpecialMember::None;
    };
    auto same_signature = [&](sema::Declared a, sema::Declared b) {
        return entity_table[a].same_qualifiers(entity_table[b]) &&
               same_parameters(type_table, entity_table[a].type.unqualified(),
                               entity_table[b].type.unqualified());
    };
    /* the class's own functions, which come first in the chain, and the
       copies at its end if it has any */
    OwnedArray<sema::Declared> chain;
    for (sema::Declared overload : overloads_of(head))
        chain.append(overload);
    size_t own_count = 0;
    while (own_count < chain.size() &&
           entity_table[chain[own_count]].enclosing == c &&
           !entity_table[chain[own_count]].details().using_shadow_of)
        own_count++;
    bool copies = own_count < chain.size() &&
                  entity_table[chain[own_count]].details().using_shadow_of;
    OwnedArray<sema::Function> visible;
    overload_set(head, visible);
    OwnedArray<sema::Function> present; /* what the base's functions are */
    for (sema::Function f : visible) {
        if (entity_table[f].enclosing == c)
            continue;
        if (!plain(f))
            return not_supported_because(
                n, "namespace.udecl",
                "a base function the using-declaration cannot merge");
        present.append(f);
    }
    if (!plain(e))
        return not_supported_because(
            n, "namespace.udecl",
            "a named function the using-declaration cannot merge");
    /* (in a block the same signature from two namespaces is no conflict
       until a call: ambiguous, [namespace.udecl]/12 example) */
    bool is_class = entity_table[c].kind == Entity::Kind::ClassType;
    OwnedArray<sema::Function> introduced;
    OwnedArray<sema::Function> found;
    overload_set(e, found);
    for (sema::Function f : found) {
        if (!plain(f))
            return not_supported_because(
                n, "namespace.udecl",
                "an introduced function the using-declaration cannot merge");
        bool skip = false;
        for (sema::Function o : visible) {
            if (o == f) {
                skip = true; /* /9: introduced already */
            } else if (same_signature(o, f)) {
                /* [namespace.udecl]/14: in a block, one declared there
                   (no using-declaration's) with the signature of a
                   function named conflicts */
                if (!is_class && !instantiating && !class_instantiating &&
                    !instantiation_depth &&
                    !entity_table[o].details().using_shadow_of)
                    for (const UsingHiddenType &b : block_function_scopes)
                        if (b.scope == c && b.name == name)
                            return ill_formed_at_token(
                                t,
                                "a using-declaration shall not name a "
                                "function with the same name and "
                                "parameter-type-list as one declared in the "
                                "block",
                                "namespace.udecl");
                if (entity_table[o].enclosing == c)
                    skip = true; /* /15: hidden by the class's own */
            }
        }
        for (sema::Function o : introduced)
            if (is_class && same_signature(o, f))
                return not_supported_because(
                    n, "namespace.udecl",
                    "two introduced functions with the same signature");
        if (!skip)
            introduced.append(f);
    }
    /* (the templates are found through the first function of the name's
       chain: the holder's copy has to be it) */
    if (template_holder) {
        Optional<sema::Declared> first_of_chain;
        if (own_count || copies)
            first_of_chain = chain[0];
        else if (!present.empty())
            first_of_chain = present[0];
        else if (!introduced.empty())
            first_of_chain = introduced[0];
        /* (a shadowed head holds a name of its own, the base's as its
           using_shadow_of) */
        EntityIndex first_templates;
        if (first_of_chain)
            first_templates =
                entity_table[first_of_chain.value()].details().member_templates;
        if (first_templates &&
            entity_table[first_templates].details().using_shadow_of)
            first_templates =
                entity_table[first_templates].details().using_shadow_of;
        if (own_count || !first_of_chain ||
            first_templates != entity_table[template_holder.value()]
                                   .details()
                                   .member_templates)
            return not_supported_because(
                n, "namespace.udecl",
                "member function templates of a base after another function "
                "of the name");
    }
    auto shadow = [&](sema::Function f) {
        Entity copy = entity_table[f];
        entity_table.set(copy, &EntityDetails::next_overload, 0);
        entity_table.set(copy, &EntityDetails::using_shadow_of, f.index());
        const sema::FunctionDeclaration s = new_function(name, copy.enclosing);
        entity_table[s] = copy;
        return s;
    };
    Optional<sema::Declared> last;
    if (copies) {
        last = chain[chain.size() - 1];
    } else {
        /* the class's own, then a copy of each function of the bases */
        if (own_count)
            last = chain[own_count - 1];
        for (sema::Function f : present) {
            const sema::FunctionDeclaration s = shadow(f);
            if (last)
                entity_table.set(entity_table[last.value()],
                                 &EntityDetails::next_overload, s);
            else
                entity_table.bind_using(c, name, s);
            last = s;
        }
    }
    for (sema::Function f : introduced) {
        const sema::FunctionDeclaration s = shadow(f);
        entity_table.set(entity_table[last.value()],
                         &EntityDetails::next_overload, s);
        last = s;
    }
    used(t, e);
    return AnalysisResult::WellFormed;
}

/*
 *     using-declarator:
 *         typename_opt nested-name-specifier unqualified-id
 *
 * The name is bound in the scope of the using-declaration to the entity it
 * names ([namespace.udecl]/1), marked as bound by a using-declaration: a
 * declaration of the name there does not redeclare the entity
 * ([dcl.meaning]/1: "the member shall not merely have been introduced by a
 * using-declaration").  A set of overloaded functions and function templates
 * of a namespace is followed; other sets of more than one declaration (a
 * class and what hides it found in two namespaces) have no rules yet.
 */
/*
 * using Base::operator T: the conversion functions to T are inherited
 * already ([class.conv.fct]/4); the using-declaration gives them the
 * member-declaration's access ([namespace.udecl]/19).
 */
AnalysisResult SemanticAnalysis::using_conversion(UsingDeclarator n,
                                                  SyntaxRef id)
{
    VTRY_VALUE(q, nested_name_specifier(n.nested_name_specifier()));
    QualifiedType type;
    VTRY(r, conversion_type(id, type));
    bool ambiguous = false;
    if (!defining_class || q.entity.namespace_scope() ||
        !q.entity.class_scope() ||
        !base_step(defining_class, q.entity.to_class(), ambiguous))
        return not_supported_because(
            n, "namespace.udecl",
            "a using of a conversion function of a class not found as a base");
    const sema::Class c = defining_class.value();
    OwnedArray<sema::Function> functions;
    OwnedArray<sema::Declared> templates;
    if (!visible_conversion_functions(q.entity.to_class(), functions,
                                      templates))
        return not_supported_because(
            n, "namespace.udecl",
            "a using of a conversion function that is not known");
    bool named = false;
    for (sema::Function f : functions) {
        if (signature(f).result() != type)
            continue;
        if (!accessible(declared_of(f), c))
            return ill_formed(
                n, "a using-declaration shall name an accessible member",
                "namespace.udecl");
        /* recorded whatever the base's access: the base itself may be
           inaccessible */
        using_accesses.append(
            {.member = f, .c = c, .access = declaration_access});
        using_conversions.append({.member = f, .c = c});
        named = true;
    }
    if (!named)
        return not_supported_because(
            n, "namespace.udecl",
            "a using of a conversion function no base declares as such");
    return AnalysisResult::WellFormed;
}

/* whether none of the member function templates of the name of head are
   class c's own: all brought in by using-declarations (a pack's elements,
   one base each) */
bool SemanticAnalysis::no_own_member_templates(sema::Class c,
                                               sema::Function head) const
{
    const Optional<sema::Declared> held =
        declared_or_none(entity_table[head].details().member_templates);
    if (!held)
        return true;
    const RecordChains &chains = held_templates();
    for (uint32_t i = chains.first(index_of(held)); i; i = chains.after(i)) {
        const FunctionTemplate &t =
            function_templates[TemplateRef::from_number(i)];
        if (t.name == index_of(held) && entity_table[t.entity].enclosing == c)
            return false;
    }
    return true;
}

/*
 * [namespace.udecl]/9: "A using-declaration is a declaration and can
 * therefore be used repeatedly where (and only where) multiple declarations
 * are allowed": not twice in a class.  A declaration is the same as another
 * by what it names, not by the names it introduced: [impl.clang] clang takes
 * a using-declarator of an enumerator and a using-enum-declaration of its
 * enumeration for two declarations (the standard, [enum.udecl]/2, makes the
 * second one using-declaration for each enumerator), and a using-enum-
 * declaration repeated is one even when the enumeration has no enumerators.
 */
AnalysisResult SemanticAnalysis::using_declared_once(sema::Scope scope,
                                                     sema::Declared target,
                                                     TokenIndex at)
{
    if (!scope.class_scope())
        return AnalysisResult::WellFormed;
    const size_t at_scope = scope.index().index();
    uint32_t latest = 0;
    if (at_scope < using_enumerator_latest.size())
        latest = using_enumerator_latest[at_scope];
    for (uint32_t i = latest; i;
         i = using_enumerator_declarations[i - 1].previous_in_scope) {
        const UsingEnumeratorDeclaration &u =
            using_enumerator_declarations[i - 1];
        if (u.target != target)
            continue;
        /* (an enumerator and its enumeration are two targets: clang takes
           them for two declarations) */
        if (target.as_enumeration())
            return ill_formed_at_token(at,
                                       "a using-enum-declaration shall not be "
                                       "repeated where multiple declarations "
                                       "are not allowed, in a class",
                                       "namespace.udecl");
        return ill_formed_at_token(at,
                                   "a using-declaration shall not be "
                                   "repeated where multiple declarations "
                                   "are not allowed, in a class",
                                   "namespace.udecl");
    }
    using_enumerator_declarations.append(
        {.target = target, .previous_in_scope = latest});
    if (using_enumerator_latest.size() <= at_scope)
        using_enumerator_latest.resize_zeroed(at_scope + 1);
    using_enumerator_latest[at_scope] = using_enumerator_declarations.size();
    return AnalysisResult::WellFormed;
}

Access SemanticAnalysis::introduced_access(sema::Scope scope) const
{
    if (scope.class_scope())
        return declaration_access;
    return Access::Public;
}

/*
 * [namespace.udecl]/1: a using-declarator naming the enumerator e "introduces
 * a set of declarations into the declarative region in which the
 * using-declaration appears", and [enum.udecl]/2 has a using-enum-declaration
 * do the same "as if by a using-declaration for each enumerator"; this is
 * that, for one enumerator, in the scope the declaration is in (n for a
 * refusal, at for a diagnostic).
 *
 * [namespace.udecl]/9: "A using-declaration is a declaration and can
 * therefore be used repeatedly where (and only where) multiple declarations
 * are allowed": not twice in a class.  /12: "the restrictions on
 * declarations of the same name in the same declarative region also apply to
 * using-declarations", [basic.scope.declarative]/4: a variable, function or
 * another enumerator of the name conflicts, and [basic.scope.hiding]/2: a
 * class or enumeration name is hidden by the enumerator.
 */
AnalysisResult SemanticAnalysis::introduce_using(SyntaxRef n, sema::Scope scope,
                                                 sema::Enumerator e,
                                                 TokenIndex at)
{
    const Optional<sema::Declared> prior = scope.bound(e.name());
    /* the name is already bound to this enumerator: this declaration
       introduces the same entity again ([namespace.udecl]/9), and in a class
       the binding takes the access this declaration gives it: [impl.clang]
       the last using-declaration of the enumerator in a class decides the
       access ([namespace.udecl]/19 has each declaration give its own) */
    if (prior && e.is_same_constant_as(prior.value())) {
        if (scope.class_scope() && scope.bound_by_using(e.name()))
            entity_table.bind_using(scope, e.name(), e,
                                    introduced_access(scope));
        return AnalysisResult::WellFormed;
    }
    if (prior) {
        switch (prior->overlap_with_enumerator()) {
        case sema::NameOverlap::Conflict:
            return ill_formed_at_token(at,
                                       "the target of a using-declaration "
                                       "conflicts with a declaration of the "
                                       "name in its scope",
                                       "basic.scope.declarative");
        case sema::NameOverlap::Hidden:
            /* (an enumerator that hides a class of its own scope too keeps
               the one hidden type its entity has) */
            if (e.hidden_type())
                return not_supported_because(
                    n, "namespace.udecl",
                    "a using of an enumerator that hides a name in its own "
                    "scope beside a class or enumeration of the name");
            hide_type_by_using(scope, e.name(), prior.value());
            break;
        case sema::NameOverlap::NotJudged:
            return not_supported_because(
                n, "namespace.udecl",
                "a using of an enumerator beside a declaration of the name");
        }
    }
    entity_table.bind_using(scope, e.name(), e, introduced_access(scope));
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.udecl]/3: "In a using-declaration used as a member-declaration,
 * each using-declarator shall either name an enumerator or have a
 * nested-name-specifier naming a base class of the class being defined", /7:
 * "A using-declaration that names a class member other than an enumerator
 * shall be a member-declaration" (before C++20, C++17's /8, with no exception
 * for an enumerator), and from C++20 [enum.udecl] and P1099R5: an enumerator
 * is named through its enumeration.  [ext:clang_later_edition_features]
 * before C++20 a using-declaration at namespace or block scope names an
 * enumerator of a scoped enumeration, and in a class one of a base's
 * enumeration, with clang's warning.
 */
SemanticAnalysis::EnumeratorUse
SemanticAnalysis::enumerator_use(sema::Scope nominated)
{
    const bool cxx20 =
        tokens.files.behavior.edition >= StandardEdition::Cplusplus20;
    if (const Optional<sema::Enumeration> enumeration =
            nominated.as_enumeration()) {
        const sema::Scope home = enumeration->enclosing();
        if (cxx20)
            return EnumeratorUse::Introduce;
        if (defining_class) {
            /* [ext:clang_later_edition_features] the enumeration of a base
               of the class being defined */
            if (home.class_scope() && home != scope_of(defining_class) &&
                derived_from(defining_class.value(), home.to_class()))
                return EnumeratorUse::Introduce;
            return EnumeratorUse::Generic;
        }
        if (home.class_scope())
            return EnumeratorUse::ClassMemberOutsideClass;
        return EnumeratorUse::IntroduceAsExtension;
    }
    if (!cxx20)
        return EnumeratorUse::Generic;
    /* the enumerator of a namespace's, or (outside a class definition) of a
       class's, member */
    if ((nominated.namespace_scope() && defining_class) ||
        (nominated.class_scope() && !defining_class))
        return EnumeratorUse::Introduce;
    return EnumeratorUse::Generic;
}

/* [namespace.udecl]/1: the using-declarator at t names the enumerator e, in
   the scope of the declaration (the class being defined, or the current
   one) */
AnalysisResult SemanticAnalysis::using_enumerator(UsingDeclarator n,
                                                  TokenIndex t,
                                                  sema::Enumerator e)
{
    sema::Scope scope = current_scope;
    if (defining_class)
        scope = scope_of(defining_class);
    VTRY(once, using_declared_once(scope, e, t));
    VTRY(introduced, introduce_using(n, scope, e, t));
    used(t, e);
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.udecl]/19: a using-declarator with typename names a type
 * ([temp.res]/5): "the name introduced is a synonym" for it, here a typedef
 * of the type typename Q::name has (a dependent one when Q is dependent,
 * [temp.dep.type]/9).
 */
AnalysisResult SemanticAnalysis::using_typename(UsingDeclarator n,
                                                bool if_exists)
{
    TypeIndex type = 0;
    Qualifiers cv = cv_none;
    if (defining_class && function_state.active)
        return not_supported_because(
            n, "namespace.udecl",
            "a using typename in a function of a class definition");
    /* [namespace.udecl]/1: the name is a member of the namespace or
       class the nested-name-specifier nominates; one that has none of the
       name (a namespace, or a complete class not dependent) is clang's "no
       member named" */
    Optional<sema::Declared> imported;
    bool class_member = false;
    {
        VTRY_VALUE(q, nested_name_specifier(n.nested_name_specifier()));
        uint32_t name = tokens.identifier(first_element(n.elements(2)).token());
        if (current_scope.namespace_scope())
            using_sites.append(
                {.name = name,
                 .location =
                     tokens[first_element(n.elements(2)).token()].location});
        LookupResult found;
        bool definite = false;
        if (!q.entity.is_global() && q.entity.namespace_scope()) {
            found = lookup_in_namespace(q.entity, name, LookupFilter::Any);
            definite = true;
        } else if (!q.entity.is_global() && q.entity.class_scope() &&
                   entity_table[q.entity].details().size &&
                   !depends_on_template_parameter(
                       entity_table[q.entity].type)) {
            found = lookup_qualified(q.entity, name, LookupFilter::Any);
            definite = true;
        }
        /* ([ext:clang_using_declarator_attributes] using_if_exists lets it name
           nothing) */
        /* (in an instantiation the pack's attributes after the ellipsis
           are not seen: not judged) */
        if (definite && !if_exists && !instantiation_depth && !found.entity &&
            !found.unknown_entity && !found.unknown && !found.ambiguous)
            return ill_formed_at_token(first_element(n.elements(2)).token(),
                                       "the name of a using-declarator shall "
                                       "be a member of the scope its "
                                       "nested-name-specifier nominates",
                                       "namespace.udecl");
        if (definite && if_exists && !found.entity && !found.unknown_entity &&
            !found.unknown && !found.ambiguous)
            return AnalysisResult::WellFormed;
        if (definite && instantiation_depth && !found.entity &&
            !found.unknown_entity && !found.unknown && !found.ambiguous)
            return not_supported_because(
                n, "namespace.udecl",
                "an instantiated using typename naming nothing, whose "
                "attributes (using_if_exists) are not seen");
        class_member = q.entity.class_scope();
        if (found.entity && !q.entity.is_global() &&
            q.entity.namespace_scope() &&
            found.entity->names_class_or_enumeration())
            imported = found.entity;
    }
    VTRY(r, typename_type(n, type, cv));
    if (!type)
        return not_supported_because(n, "namespace.udecl",
                                     "a using typename that names no type");
    TypedefMeaning t;
    t.name = first_element(n.elements(2)).token();
    t.type = QualifiedType::make(type, cv);
    if (defining_class)
        return member_typedef(defining_class.value(), n, t, declaration_access);
    /* [namespace.udecl]/7 */
    if (class_member)
        return ill_formed_at_token(t.name,
                                   "a using-declaration that names a class "
                                   "member other than an enumerator shall "
                                   "be a member-declaration",
                                   "namespace.udecl");
    /* a namespace's class or enumeration stays one (struct T names it);
       one that conflicts is judged as the typedef-name below */
    if (imported) {
        uint32_t name = tokens.identifier(t.name);
        Optional<sema::Declared> prior = find_declared(current_scope, name);
        bool same_alias =
            prior && entity_table[prior].kind == Entity::Kind::TypedefName &&
            entity_table[prior].type == t.type;
        if (!prior || prior == imported || same_alias) {
            if (!prior || same_alias)
                entity_table.bind_using(current_scope, name, imported.value());
            used(t.name, imported.value());
            return AnalysisResult::WellFormed;
        }
    }
    /* at namespace or block scope: the synonym declared there as a
       typedef-name would be ([dcl.typedef]/1) */
    Specified s;
    s.typedef_ = true;
    s.type = t.type;
    s.has_type = true;
    Optional<sema::Declared> declared;
    return declare(n, t.name, Entity::Kind::TypedefName, t.type, s,
                   ExceptionSpecification{}, false, false, declared);
}

AnalysisResult SemanticAnalysis::using_declarator(UsingDeclarator n,
                                                  bool if_exists)
{
    if (n.size() == 3 &&
        first_element(n.elements()).is(StandardKeyword::Typename) &&
        first_element(n.elements(1)).is(SyntaxKind::NestedNameSpecifier) &&
        first_element(n.elements(2)).is_identifier())
        return using_typename(n, if_exists);
    if (n.size() != 2 || !n.nested_name_specifier())
        return not_supported_because(
            n, "namespace.udecl",
            "a using-declarator with no nested-name-specifier");
    TokenIndex t = 0;
    if (n.identifier()) {
        t = n.identifier().token();
    } else if (auto function =
                   first_element(n.elements(1)).operator_function_id()) {
        /* [over.oper]/1: operator() names the operator function: the
           keyword's token takes the operator's name */
        DeclaratorMeaning function_name;
        VTRY(r, operator_function_id(function, function_name));
        t = function_name.id;
    } else if (auto literal =
                   first_element(n.elements(1)).literal_operator_id()) {
        DeclaratorMeaning function_name;
        VTRY(r, literal_operator_id(literal, function_name));
        t = function_name.id;
    } else if (auto conversion =
                   first_element(n.elements(1)).conversion_function_id()) {
        return using_conversion(n, conversion);
    } else {
        return not_supported_because(n, "namespace.udecl",
                                     "a using-declaration of a destructor");
    }
    VTRY_VALUE(q, nested_name_specifier(n.nested_name_specifier()));
    uint32_t name = tokens.identifier(t);
    if (current_scope.namespace_scope())
        using_sites.append({.name = name, .location = tokens[t].location});
    /* [class.qual]/2: the name of the class in its own scope names its
       constructors: [namespace.udecl]/3 inheriting constructors */
    if (defining_class && !q.entity.namespace_scope() &&
        q.entity.class_scope()) {
        if (name == entity_table[q.entity].name)
            return inheriting_using(n, t, q.entity.to_class());
        /* [class.qual]/2.2: "in a using-declarator of a using-declaration
           that is a member-declaration, if the name specified after the
           nested-name-specifier is the same as the identifier or the
           simple-template-id's template-name in the last component of the
           nested-name-specifier, the name is instead considered to name
           the constructor of class C." */
        /* (before C++11 such a name is the member of that name: clang) */
        bool later =
            tokens.files.behavior.edition >= StandardEdition::Cplusplus11;
        uint32_t last_name = 0;
        for (auto part : n.nested_name_specifier().parts()) {
            if (part.name.is_identifier()) {
                last_name = tokens.identifier(part.name.token());
            } else if (part.name.is(SyntaxKind::SimpleTemplateId)) {
                SyntaxElement first = first_element(part.name.elements());
                if (first.is_identifier())
                    last_name = tokens.identifier(first.token());
                else
                    last_name = 0;
            } else {
                last_name = 0;
            }
        }
        if (later && last_name == name)
            return inheriting_using(n, t, q.entity.to_class());
        Optional<sema::Declared> alias =
            find_declared(scope_of(defining_class), name);
        if (later && alias &&
            entity_table[alias].kind == Entity::Kind::TypedefName &&
            entity_table[alias].type.unqualified() ==
                entity_table[q.entity].type.unqualified())
            return inheriting_using(n, t, q.entity.to_class());
    }
    /* (the base's implicit assignment operators are named: entities) */
    if (defining_class && is_class_entity(q.entity) &&
        name == operator_name(PreprocessingOpOrPunc::Equal)) {
        VTRY(declared, named_assignment_operators(q.entity.to_class(), n));
    }
    LookupResult found = lookup_qualified(q.entity, name, LookupFilter::Any);
    /* [temp.res]/5 (with [namespace.udecl]/20's typename): a qualifier
       that was dependent in the template (it names a template argument)
       whose using-declarator turns out to name a type without typename
       ([impl.clang] "dependent using declaration resolved to type without
       'typename'") */
    if (instantiation_depth && found.entity && !found.ambiguous &&
        found.entity->names_type()) {
        SyntaxRef qualifier = n.nested_name_specifier();
        bool bound = false;
        for (TokenIndex u = qualifier.first_token(); u < qualifier.end_token();
             u++) {
            if (tokens[u].kind != TokenKind::Identifier)
                continue;
            Optional<sema::Declared> e =
                lookup_unqualified(tokens.identifier(u), LookupFilter::Any)
                    .entity;
            bound = bound || (e && entity_table[e].argument_bound);
        }
        if (bound)
            return ill_formed(n,
                              "a using-declarator whose dependent qualifier "
                              "names a type needs typename",
                              "temp.res");
    }
    /* [namespace.udecl]/1: "If the using-declarator names ... a set of
       declarations, the using-declarator introduces the declarator's name
       as a synonym for that set" of overloaded functions and function
       templates: their name is held by an entity of its own
       (held_by_template), which calls resolve the overloads of.  It is
       bound here, or its templates and functions join the set the name
       already denotes here (/11: declarations of the set added later are
       not, which copies of its records give) */
    Optional<sema::Declared> held = found.unknown_entity;
    /* [namespace.udecl]/1: a class, alias or variable template's name (held
       by its entity as a function template's is) is a synonym for it
       here: the same entity bound in this scope */
    if (found.unknown && !found.ambiguous && held && !defining_class &&
        q.entity.namespace_scope() && !function_template_of(held) &&
        (class_template_of(held) || alias_template_of(held) ||
         variable_template_of(held))) {
        Optional<sema::Declared> prior = find_declared(current_scope, name);
        /* [namespace.udecl]/14: a declaration of the name in this
           namespace conflicts with the target (no overloading of a class,
           alias or variable template) */
        if (prior && prior != held.value() &&
            entity_table[prior].enclosing == current_scope &&
            !entity_table.bound_by_using(current_scope, name))
            return ill_formed(n,
                              "the target of a using-declaration conflicts "
                              "with a declaration of the name in the "
                              "namespace",
                              "namespace.udecl");
        if (prior && prior != held.value())
            return not_supported_because(
                n, "namespace.udecl",
                "a using of a template name already bound otherwise");
        if (!prior)
            entity_table.bind_using(current_scope, name, held.value());
        used(t, held);
        return AnalysisResult::WellFormed;
    }
    /* [namespace.udecl]/1, /3: a base's member class or alias template
       named in a class is a synonym for it in the class (LLVM's
       TrailingObjects: using ParentType::OverloadToken) */
    if (found.unknown && !found.ambiguous && held && defining_class &&
        !q.entity.namespace_scope() && q.entity.class_scope() &&
        !function_template_of(held) &&
        (class_template_of(held) || alias_template_of(held))) {
        bool amb = false;
        if (base_step((scope_of(defining_class)).as_class(),
                      q.entity.to_class(), amb)) {
            if (name == entity_table[scope_of(defining_class)].name)
                return ill_formed(n,
                                  "a member shall not have the name of its "
                                  "class",
                                  "class.mem");
            Optional<sema::Declared> prior =
                find_declared(scope_of(defining_class), name);
            if (prior && prior != held.value())
                return not_supported_because(
                    n, "namespace.udecl",
                    "a using of a member template name already bound "
                    "otherwise");
            if (!accessible(held.value(), defining_class))
                return ill_formed(
                    n, "a using-declaration shall name an accessible member",
                    "namespace.udecl");
            if (!prior)
                entity_table.bind_using(scope_of(defining_class), name,
                                        held.value(), declaration_access);
            if (entity_table[index_of(held)].access != declaration_access)
                using_accesses.append({.member = held.value(),
                                       .c = defining_class.value(),
                                       .access = declaration_access});
            used(t, held);
            return AnalysisResult::WellFormed;
        }
    }
    bool class_base_template_using = false;
    if (found.unknown && !found.ambiguous && held && defining_class &&
        !q.entity.namespace_scope() && q.entity.class_scope() &&
        member_function_template_of(held)) {
        bool amb = false;
        if (base_step((scope_of(defining_class)).as_class(),
                      q.entity.to_class(), amb))
            class_base_template_using = true;
    }
    if (found.unknown && !found.ambiguous && held &&
        ((!defining_class && q.entity.namespace_scope() &&
          function_template_of(held)) ||
         class_base_template_using)) {
        sema::Scope scope = current_scope;
        if (defining_class)
            scope = scope_of(defining_class);
        Optional<sema::Declared> prior =
            declared_or_none(entity_table.find(scope, name));
        if (!prior) {
            /* [namespace.udecl]/19: the base's member function templates
               are members of this class with the using-declaration's
               access (LLVM's ilist_detail::NodeAccess, whose protected
               static templates a derived class makes public) */
            if (class_base_template_using)
                entity_table.bind_using(scope, name, held.value(),
                                        declaration_access);
            else
                entity_table.bind_using(scope, name, held.value());
        } else if (prior != held && class_base_template_using &&
                   entity_table[prior.value()].kind == Entity::Kind::Function &&
                   entity_table[prior.value()].enclosing == scope &&
                   no_own_member_templates(scope.to_class(),
                                           function_of(index_of(prior)))) {
            /* [namespace.udecl]/14: the base's member function templates
               beside the class's own functions of the name, which keep
               it (as one declared after the using-declaration,
               introduce_member_templates) */
            introduce_member_templates(
                scope.to_class(), function_of(index_of(prior)), held.value());
        } else if (prior != held && class_base_template_using &&
                   entity_table[prior.value()].kind == Entity::Kind::Function &&
                   entity_table[prior.value()].enclosing != scope) {
            /* [namespace.udecl]/15: the functions an earlier
               using-declaration brought from another base, and now this
               base's member function templates of the name (Boost.Cobalt's
               await_transform of promise_cancellation_base, then of
               enable_await_deferred): the functions shadowed in the class,
               the templates joined to them, as when the templates came
               first */
            OwnedArray<sema::Function> functions;
            overload_set(function_or_none(prior.value()), functions);
            Optional<sema::Declared> head;
            Optional<sema::Declared> last;
            for (sema::Function f : functions) {
                Entity copy = entity_table[f];
                entity_table.set(copy, &EntityDetails::next_overload, 0);
                entity_table.set(copy, &EntityDetails::member_templates, 0);
                entity_table.set(copy, &EntityDetails::using_shadow_of, f);
                copy.enclosing = scope;
                const sema::FunctionDeclaration shadow =
                    new_function(name, scope);
                entity_table[shadow] = copy;
                if (!head)
                    head = shadow;
                else
                    entity_table.set(entity_table[last.value()],
                                     &EntityDetails::next_overload, shadow);
                last = shadow;
            }
            if (head) {
                /* (the templates one of the functions already held stay
                   the class's: a name shadowing that holder, which the new
                   templates join) */
                EntityIndex base_holder = held.value().index();
                for (sema::Function f : functions)
                    if (entity_table[f].details().member_templates) {
                        base_holder =
                            entity_table[f].details().member_templates;
                        break;
                    }
                const sema::DeclaredDeclaration templates =
                    new_held_name(name, scope);
                entity_table.set(entity_table[templates],
                                 &EntityDetails::using_shadow_of, base_holder);
                entity_table.set(entity_table[head.value()],
                                 &EntityDetails::member_templates,
                                 templates.index());
                if (base_holder != held.value().index())
                    introduce_member_templates(scope.to_class(),
                                               function_of(head.value()),
                                               held.value());
                entity_table.bind(scope, name, head.value(), true,
                                  declaration_access);
            }
        } else if (prior != held) {
            bool poisoned = false;
            if (entity_table[prior.value()].kind == Entity::Kind::Function) {
                /* (as function_template_definition holds the name of
                   functions declared before a template) */
                OwnedArray<sema::Function> functions;
                overload_set(function_or_none(index_of(prior)), functions);
                prior = new_held_name(name, scope);
                entity_table[prior.value()].held_by_template = true;
                entity_table.bind_using(scope, name, prior.value());
                for (sema::Function f : functions)
                    template_name_functions.append(
                        {.name = index_of(prior), .function = function_of(f)});
            } else if (!entity_table[prior.value()].held_by_template) {
                return not_supported_because(
                    n, "over",
                    "a template name using over a non-function declaration");
            } else if (!function_template_of(prior) &&
                       !member_function_template_of(prior)) {
                /* a name whose function templates are all unusable (it
                   also names something calls of them cannot resolve)
                   stays so: what joins it is unusable too, and a call of
                   it is refused */
                for (const FunctionTemplate &t3 : function_templates)
                    if (t3.name == index_of(prior) && !t3.is_class &&
                        !t3.is_alias && !t3.is_variable)
                        poisoned = true;
                if (!poisoned)
                    return not_supported_because(n, "over",
                                                 "a template name using over "
                                                 "unusable function templates");
            }
            /* [namespace.udecl]/1, /9: two paths can introduce the same
               declaration. Merge by entity identity, keeping distinct
               functions even when their parameter types match. */
            for (size_t i = 0, k = function_templates.size(); i < k; i++) {
                const FunctionTemplate &imported =
                    function_templates.at_index(i);
                if (imported.name != index_of(held) || imported.unusable)
                    continue;
                bool present = false;
                for (const FunctionTemplate &t2 : function_templates)
                    if (t2.name == index_of(prior) &&
                        t2.entity == imported.entity) {
                        present = true;
                        break;
                    }
                if (present)
                    continue;
                /* [namespace.udecl]/14: a member function template of the
                   class hides the base's with the same name,
                   parameter-type-list, qualifiers and template-head */
                if (class_base_template_using)
                    for (const FunctionTemplate &own : function_templates)
                        if (own.name == index_of(prior) && !own.unusable &&
                            entity_table[own.entity].enclosing == scope &&
                            entity_table[own.entity].same_qualifiers(
                                entity_table[imported.entity]) &&
                            equivalent_template(
                                own, imported.declaration,
                                imported.first_parameter,
                                imported.parameter_count,
                                entity_table[imported.entity].type)) {
                            present = true;
                            break;
                        }
                if (present)
                    continue;
                FunctionTemplate copy = imported;
                copy.name = index_of(prior);
                copy.unusable = poisoned;
                new_template(copy);
            }
            for (size_t i = 0, k = template_name_functions.size(); i < k; i++) {
                const TemplateNameFunction imported =
                    template_name_functions[i];
                if (imported.name != index_of(held))
                    continue;
                bool present = false;
                for (const TemplateNameFunction &f : template_name_functions)
                    if (f.name == index_of(prior) &&
                        f.function == imported.function) {
                        present = true;
                        break;
                    }
                if (!present)
                    template_name_functions.append(
                        {.name = index_of(prior),
                         .function = imported.function});
            }
        }
        used(t, held);
        return AnalysisResult::WellFormed;
    }
    if (found.unknown && q.entity.namespace_scope() &&
        entity_table[current_scope].kind != Entity::Kind::ClassType &&
        !strcmp(found.unknown_because, "namespace.udir")) {
        /* [namespace.udecl]/1, [namespace.udir]/6: the functions of
           several namespaces the using-directives of the one named
           nominate are each introduced, joined as one overload set */
        OwnedArray<sema::Declared> declared;
        LookupResult again = with_value(collected_names, declared, [&] {
            return lookup_qualified(q.entity, name, LookupFilter::Any);
        });
        if (functions_of_several_namespaces(again, declared)) {
            for (sema::Declared d : declared) {
                entity_table[d].named_by_using = true;
                Optional<sema::Declared> prior =
                    find_declared(current_scope, name);
                if (!prior) {
                    entity_table.bind_using(current_scope, name, d);
                    continue;
                }
                if (entity_table[prior].kind != Entity::Kind::Function)
                    return not_supported_because(
                        n, "namespace.udecl",
                        "a using-declaration of functions of several "
                        "namespaces over another kind of name");
                VTRY(joined, using_join_chains(n, t, current_scope, name,
                                               function_of(prior.value()),
                                               function_of(d)));
            }
            used(t, declared[0]);
            return AnalysisResult::WellFormed;
        }
    }
    if (found.unknown)
        return not_supported_because(
            n, "over", "a using-declaration of a name with unknown lookup");
    /* clang's using_if_exists: "the using-declaration is ignored if the
       name is not found" (a name an unsupported declaration declares
       is not found either, so this trusts the library's headers) */
    if (if_exists && !found.ambiguous && !found.entity)
        return AnalysisResult::WellFormed;
    /* [namespace.udecl], [class.member.lookup]: a class's members are all
       declared, so a name it does not have is none */
    if (!found.ambiguous && !found.entity && !q.entity.namespace_scope() &&
        q.entity.class_scope())
        return ill_formed(n, "a using-declarator names no member of the class",
                          "namespace.udecl");
    /* the declarations found in more than one namespace, or none (which
       may be ones analysis has no rules for) */
    /* (only declarations in error may declare it: a follow-on) */
    if (!found.ambiguous && !found.entity &&
        unparsed_declarers_in_error(name)) {
        AnalysisResult refused = not_supported_because(
            n, "namespace.udecl",
            "a using-declaration of a name only declarations in error "
            "declare");
        return refused;
    }
    if (found.ambiguous || !found.entity)
        return ill_formed(n,
                          "a using-declaration of an ambiguous or unfound name",
                          "namespace.udecl");
    const sema::Declared e = found.entity.value();
    Entity::Kind kind = entity_table[e].kind;
    const bool names_class_member = q.entity.class_scope();
    if (const Optional<sema::Enumerator> enumerator = e.as_enumerator()) {
        /* [namespace.udecl]/17: "all members of the set of introduced
           declarations shall be accessible": the binding lookup selected,
           named in the class before the :: ([class.access.base]/5) */
        if (names_class_member && found.bound_in &&
            found.bound_in->class_scope()) {
            const Optional<sema::NameBinding> binding =
                found.bound_in->binding(enumerator->name());
            if (binding && !binding->accessible_from(q.entity.to_class(),
                                                     found.reachable_in)) {
                VTRY(denied,
                     access_error(t,
                                  "a using-declarator shall name only members "
                                  "that are accessible",
                                  "namespace.udecl"));
            }
        }
        switch (enumerator_use(q.entity)) {
        case EnumeratorUse::Introduce:
            return using_enumerator(n, t, *enumerator);
        case EnumeratorUse::IntroduceAsExtension: {
            /* [ext:clang_later_edition_features] */
            VTRY(ext, recoverable_extension_used(
                          DiagnosticId::SemaUsingScopedEnumerator, t));
            return using_enumerator(n, t, *enumerator);
        }
        case EnumeratorUse::ClassMemberOutsideClass:
            /* [namespace.udecl]/7 (C++20; before it no exception for an
               enumerator) */
            return ill_formed(n,
                              "a using-declaration at namespace or block "
                              "scope cannot refer to a class member",
                              "namespace.udecl");
        case EnumeratorUse::Generic:
            break;
        }
    }
    if (q.entity.as_enumeration())
        /* an enumerator named through its enumeration (C++20) */
        return not_supported_because(
            n, "namespace.udecl",
            "a using-declaration qualified by neither a namespace nor a class");
    if (defining_class) {
        const sema::Class c = defining_class.value();
        /* [namespace.udecl]/3: "In a using-declaration used as a
           member-declaration, each using-declarator shall either name an
           enumerator or have a nested-name-specifier naming a base class
           of the class being defined." */
        if (q.entity.namespace_scope() && kind == Entity::Kind::None)
            return not_supported_because(n, "namespace.udecl",
                                         "a held name in a class using");
        if (q.entity.namespace_scope())
            return ill_formed_at_token(t,
                                       "in a using-declaration used as a "
                                       "member-declaration, each "
                                       "using-declarator shall have a "
                                       "nested-name-specifier naming a base "
                                       "class of the class being defined",
                                       "namespace.udecl");
        bool ambiguous = false;
        bool dependent_bases = false;
        for (sema::Base base_index : c.bases())
            if (entity_table[base_index].dependent_base)
                dependent_bases = true;
        if (!base_step(c, q.entity.to_class(), ambiguous) && !dependent_bases &&
            q.entity.class_scope() && entity_table[q.entity].defined)
            return ill_formed_at_token(
                t,
                "in a using-declaration used as a member-declaration, each "
                "using-declarator shall have a nested-name-specifier naming "
                "a base class of the class being defined",
                "namespace.udecl");
        if (!base_step(c, q.entity.to_class(), ambiguous))
            return not_supported_because(
                n, "namespace.udecl",
                "a using of a member of a class not found as a base");
        /* [namespace.udecl]/18: "All instances of the name mentioned in a
           using-declarator shall be accessible."
           [namespace.udecl]/19: "A synonym created by a using-declaration
           has the usual accessibility for a member-declaration." */
        if (kind == Entity::Kind::None)
            return not_supported_because(n, "namespace.udecl",
                                         "a using of a held name");
        for (sema::Declared overload : overloads_of(e)) {
            if (!accessible(declared_of(overload), c))
                return ill_formed_at_token(
                    t, "a using-declaration shall name an accessible member",
                    "namespace.udecl");
            if (entity_table[overload].access != declaration_access)
                using_accesses.append(
                    {.member = overload, .c = c, .access = declaration_access});
        }
        Optional<sema::Declared> own_found = find_declared(c, name);
        if (own_found) {
            const sema::Declared own = own_found.value();
            /* [namespace.udecl]/15 (C++20 /14): the base's member
               functions join the class's own of the name, which hide the
               ones with their signature (overload_set): they follow the
               own in the chain.  A member function template, a name of
               two using-declarations, or any other kind has no rules */
            /* [namespace.udecl]/9: "A using-declaration is a declaration and can therefore be used
               repeatedly where (and only where) multiple declarations are
               allowed", which a member-declaration is not: the same
               member of a base, already introduced by a using-declaration
               of this class, is a double member declaration */
            if (kind != Entity::Kind::Function && own == e &&
                entity_table[own].enclosing != c)
                return ill_formed_at_token(
                    t,
                    "a using-declaration for a member of a base class shall "
                    "not be repeated in the class: a double member "
                    "declaration",
                    "namespace.udecl");
            /* [basic.scope.declarative]/4, [namespace.udecl]/1: the base's
               variable and a variable of the class of the name (its own, or
               another base's a using-declaration introduced) are
               declarations of the name in one scope that correspond and
               do not declare the same entity (cwg400) */
            if (kind == Entity::Kind::Variable && own != e &&
                entity_table[own].kind == Entity::Kind::Variable)
                return ill_formed_at_token(
                    t,
                    "the variable a using-declaration introduces conflicts "
                    "with a declaration of the name in the class",
                    "namespace.udecl");
            if (kind == Entity::Kind::Function &&
                entity_table[e].special == Entity::SpecialMember::None &&
                entity_table[own].kind == Entity::Kind::None &&
                member_function_template_of(own)) {
                /* [namespace.udecl]/15, [temp.mem]/2: the class already has
                   member function templates of this name; shadow the base's
                   functions so the templates join the overload set without
                   mutating the base's bindings */
                OwnedArray<sema::Function> introduced;
                overload_set(function_or_none(e), introduced);
                Optional<sema::Declared> head;
                Optional<sema::Declared> last;
                for (sema::Function f : introduced) {
                    Entity copy = entity_table[f];
                    entity_table.set(copy, &EntityDetails::next_overload, 0);
                    entity_table.set(copy, &EntityDetails::member_templates, 0);
                    entity_table.set(copy, &EntityDetails::using_shadow_of, f);
                    /* [over.match.funcs]/4: "considered to be a member of
                       the derived class for the purpose of defining the type
                       of the implicit object parameter": the shadow is the
                       derived class's */
                    copy.enclosing = c;
                    const sema::FunctionDeclaration s = new_function(name, c);
                    entity_table[s] = copy;
                    if (!head)
                        head = s;
                    else
                        entity_table.set(entity_table[last.value()],
                                         &EntityDetails::next_overload, s);
                    last = s;
                }
                if (head) {
                    sema::Declared templates = own;
                    if (entity_table[own].enclosing != c) {
                        templates = declared_of(make_held_name(name, c));
                        entity_table.set(entity_table[templates],
                                         &EntityDetails::using_shadow_of, own);
                    }
                    entity_table.set(entity_table[head.value()],
                                     &EntityDetails::member_templates,
                                     templates);
                    if (entity_table[e].details().member_templates)
                        introduce_member_templates(
                            c, function_of(head.value()),
                            declared_of(
                                entity_table[e].details().member_templates));
                    entity_table.bind_using(c, name, head.value(),
                                            declaration_access);
                }
                used(t, e);
                return AnalysisResult::WellFormed;
            }
            if (kind != Entity::Kind::Function ||
                entity_table[e].special != Entity::SpecialMember::None ||
                entity_table[own].kind != Entity::Kind::Function ||
                entity_table[own].special != Entity::SpecialMember::None)
                return not_supported_because(
                    n, "namespace.udecl",
                    "a using of a name the class declares that is no plain "
                    "function");
            if (entity_table[own].enclosing != c)
                /* the name is a base's already (another using-declaration) */
                return using_join_chains(n, t, c, name, function_of(own),
                                         function_of(e));
            sema::Function last = last_overload(function_of(own), scope_at(c));
            if (entity_table[last].details().next_overload == e) {
                /* [namespace.udecl]/9: again */
                used(t, e);
                return AnalysisResult::WellFormed;
            }
            if (entity_table[last].details().next_overload)
                return using_join_chains(n, t, c, name, function_of(own),
                                         function_of(e));
            entity_table.set(entity_table[last], &EntityDetails::next_overload,
                             e);
            if (entity_table[e].details().member_templates)
                introduce_member_templates(
                    c, function_of(own),
                    declared_of(entity_table[e].details().member_templates));
            used(t, e);
            return AnalysisResult::WellFormed;
        }
        entity_table.bind_using(c, name, e, declaration_access);
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    if (names_class_member) {
        /* [namespace.udecl]/7: "A using-declaration that names a class
           member other than an enumerator shall be a member-declaration." */
        if (kind == Entity::Kind::None)
            return not_supported_because(
                n, "namespace.udecl",
                "a using of a held member outside a class");
        return ill_formed_at_token(t,
                                   "a using-declaration that names a class "
                                   "member other than an enumerator shall "
                                   "be a member-declaration",
                                   "namespace.udecl");
    }
    /* [namespace.udecl]/6: "A using-declaration shall not name a
       namespace." */
    if (kind == Entity::Kind::NamespaceEntity)
        return ill_formed_at_token(t,
                                   "a using-declaration shall not name a "
                                   "namespace",
                                   "namespace.udecl");
    sema::Scope scope = current_scope;
    Optional<sema::Declared> prior_found = find_declared(scope, name);
    if (kind == Entity::Kind::Function) {
        entity_table[e].named_by_using = true;
        record_using_defaults(function_of(e), q.entity, name);
    }
    if (!prior_found) {
        entity_table.bind_using(scope, name, e);
        if (kind == Entity::Kind::ClassType ||
            kind == Entity::Kind::TypedefName)
            using_type_sites.append({.scope = scope, .name = name, .at = t});
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    const sema::Declared prior = prior_found.value();
    Entity::Kind prior_kind = entity_table[prior].kind;
    if (prior_kind == Entity::Kind::None) {
        if (kind == Entity::Kind::Function &&
            entity_table[prior].held_by_template && scope.namespace_scope() &&
            function_template_of(prior)) {
            OwnedArray<sema::Function> functions;
            overload_set(function_or_none(e), functions);
            for (sema::Function f : functions) {
                bool present = false;
                for (const TemplateNameFunction &x : template_name_functions)
                    if (x.name == prior && x.function == f) {
                        present = true;
                        break;
                    }
                if (!present)
                    template_name_functions.append(
                        {.name = prior, .function = function_of(f)});
            }
            used(t, e);
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(
            n, "basic.scope.declarative",
            "a using over a name held by an unanalysed declaration");
    }
    if (prior == e) {
        /* [namespace.udecl]/9: "A using-declaration is a declaration and can
           therefore be used repeatedly where (and only where) multiple
           declarations are allowed." */
        /* (in a block too: clang, as CWG issue 36 was resolved; also over
           a block's own declaration of the same function or variable) */
        if (scope.namespace_scope() ||
            entity_table.bound_by_using(scope, name) || !scope.class_scope()) {
            used(t, e);
            return AnalysisResult::WellFormed;
        }
        return not_supported_because(n, "namespace.udecl",
                                     "a repeated using-declaration in a class");
    }
    /* [namespace.udecl]/12: "Since a using-declaration is a declaration, the
       restrictions on declarations of the same name in the same declarative
       region also apply to using-declarations." Two functions are overloads; a
       class or enumeration and a variable or function hide one another; a
       typedef-name may name the same type */
    if (kind == Entity::Kind::Function &&
        prior_kind == Entity::Kind::Function) {
        if (scope.namespace_scope()) {
            if (entity_table[prior].enclosing != scope)
                return using_join_chains(n, t, scope, name, function_of(prior),
                                         function_of(e));
            /* (a chain that ends with this scope's own function, which an
               earlier using-declaration of it appended to the other
               namespace's overloads: <cmath>'s std::abs after ::abs, then
               math.h's using std::abs; linking it back would close the
               chain on itself) */
            for (sema::Declared o : overloads_of(e))
                if (o == prior && o != e)
                    return using_join_chains(
                        n, t, scope, name, function_of(prior), function_of(e));
            sema::Function last = last_overload(function_or_none(prior), scope);
            if (entity_table[last].details().next_overload == e) {
                used(t, e);
                return AnalysisResult::WellFormed;
            }
            if (entity_table[last].details().next_overload)
                return using_join_chains(n, t, scope, name, function_of(prior),
                                         function_of(e));
            entity_table.set(entity_table[last], &EntityDetails::next_overload,
                             e);
            used(t, e);
            return AnalysisResult::WellFormed;
        }
        /* [namespace.udecl]/12, [basic.scope.block]/2: in a block the
           functions of the name are the block's: copies of those the
           name had and of those it now names, as a class's */
        return using_join_chains(n, t, scope, name, function_of(prior),
                                 function_of(e));
    }
    /* [basic.scope.hiding]/2: a variable or function a using-declaration
       names hides the class or enumeration the name has in the block: kept
       for the lookups that ignore non-type names */
    if (prior.names_class_or_enumeration() && e.hides_type_name() &&
        !e.hidden_type() &&
        (entity_table.bound_by_using(scope, name) ||
         entity_table[prior].enclosing == scope)) {
        hide_type_by_using(scope, name, prior);
        entity_table.bind_using(scope, name, e);
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    /* [basic.scope.hiding]/2: the class or enumeration a using-declaration
       names is hidden by the variable, function or enumerator the scope has
       already ([impl.clang] accepts either order) */
    if (e.names_class_or_enumeration() && prior.hides_type_name() &&
        !prior.hidden_type() && !using_hidden_type_of(scope, name)) {
        if (entity_table[prior].enclosing == scope)
            entity_table.set(entity_table[prior], &EntityDetails::hidden_type,
                             e);
        else
            hide_type_by_using(scope, name, declared_of(e));
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    /* [dcl.typedef]/6 (C++20 [dcl.typedef]/5 of a typedef-name redeclared
       to its type): a typedef-name, class or enumeration the using names
       that denotes the same type as the one declared here is no conflict
       (cwg101's using X::size_t beside an equal typedef, cwg407's class
       beside a typedef of it) [impl.clang] */
    if (e.names_type() && prior.names_type() &&
        e.type().unqualified() == prior.type().unqualified() &&
        entity_table[prior].type.cv() == entity_table[e].type.cv() &&
        !depends_on_template_parameter(entity_table[e].type)) {
        /* (a class replaces the typedef-name: an elaborated-type-specifier
           then finds it) */
        if (entity_table[prior].kind == Entity::Kind::TypedefName &&
            entity_table[e].kind != Entity::Kind::TypedefName &&
            /* (an aligned one keeps its name: the class has not its
               alignment) */
            !entity_table[prior].details().alignment)
            entity_table.bind_using(scope, name, e);
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    /* (an enumerator conflicts as a variable does) */
    bool plain = e.hides_type_name() && prior.hides_type_name();
    /* (two classes or enumerations: neither hides the other) */
    bool types = e.names_class_or_enumeration() &&
                 prior.names_class_or_enumeration() && prior != e;
    /* [basic.scope.declarative]/4.2 (C++98 [basic.scope.hiding]/2): a
       variable that hides the class a using-declaration brought before
       (the target's namespace declared it since) is bound over it, the
       class still the variable's hidden type */
    if (scope.namespace_scope() && kind == Entity::Kind::Variable &&
        entity_table[e].details().hidden_type == prior &&
        entity_table.bound_by_using(scope, name)) {
        entity_table.bind_using(scope, name, e);
        used(t, e);
        return AnalysisResult::WellFormed;
    }
    if ((!plain && !types) || e.hidden_type() || prior.hidden_type())
        return not_supported_because(
            n, "namespace.udecl",
            "a using that conflicts with a declaration of the name");
    /* [basic.scope.declarative]/4: "Given a set of declarations in a
       single declarative region, each of which specifies the same
       unqualified name, they shall all refer to the same entity, or all
       refer to functions and function templates" */
    return ill_formed_at_token(t,
                               "declarations of the same name in a "
                               "declarative region shall all refer to the "
                               "same entity, or all to functions",
                               "basic.scope.declarative");
}

} // namespace cplusplus
