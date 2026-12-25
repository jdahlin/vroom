/*
 * dependent-using-enum.cpp: [enum.udecl]/1 in a template's definition: the
 * elaborated-enum-specifier of a using-enum-declaration shall not name a
 * dependent type.
 *
 * Dependence is a property of the type the name denotes ([temp.dep.type]/9),
 * not of how it is spelled: the name is resolved, through the declarations
 * that precede the using-enum-declaration in the template's definition, the
 * template-parameters, the members of a non-dependent base ([temp.local]/9)
 * and the namespaces around the template, and the type found is asked.
 * An alias template's specialization is the type it is equivalent to
 * ([temp.alias]/2), a typedef member of the current instantiation is
 * dependent only if the type it names is ([temp.dep.type]/10), a member
 * class or enumeration of the current instantiation is ([temp.dep.type]/9),
 * and a name that cannot be resolved here is not judged (Unknown): the
 * instantiation analyses it.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/* the syntax between a template's definition and one using-enum-declaration,
   and what the dependence of a name written in it needs */
struct SemanticAnalysis::UsingEnumProbe {
    struct Level {
        SyntaxRef node;
        /* the index of the child the path goes through */
        uint32_t child = 0;
    };
    /* where a name is looked up from: the children of levels[level] before
       child index before, then each outer level's before the child its path
       goes through */
    struct Visible {
        size_t level = 0;
        uint32_t before = 0;
    };
    /* what declares a name in the definition */
    struct Declaration {
        enum class Kind : uint8_t { None, Typedef, Type } kind = Kind::None;
        SyntaxElement type;
        Visible at;
    };

    SemanticAnalysis &analysis;
    sema::Scope parameters;
    uint32_t injected_name = 0;
    OwnedArray<sema::Scope> bases;
    OwnedArray<Level> levels;
    uint32_t depth = 0;

    UsingEnumDependence either(UsingEnumDependence a,
                               UsingEnumDependence b) const
    {
        if (a == UsingEnumDependence::Yes || b == UsingEnumDependence::Yes)
            return UsingEnumDependence::Yes;
        if (a == UsingEnumDependence::Unknown ||
            b == UsingEnumDependence::Unknown)
            return UsingEnumDependence::Unknown;
        return UsingEnumDependence::No;
    }

    bool is_scope_operator_before(TokenIndex t) const
    {
        return SyntaxElement::from_token(t - 1).is(
            PreprocessingOpOrPunc::ColonColon);
    }

    /* the name a class-head or an enum-head declares, 0 if none */
    uint32_t head_name(SyntaxRef specifier) const
    {
        if (!specifier.size())
            return 0;
        const SyntaxRef head = first_element(specifier.elements());
        if (specifier.is(SyntaxKind::ClassSpecifier)) {
            const SyntaxElement name = analysis.class_head_name(head);
            if (name && name.is_token() &&
                analysis.tokens[name.token()].kind == TokenKind::Identifier)
                return analysis.tokens.identifier(name.token());
            return 0;
        }
        for (SyntaxElement c : head.elements())
            if (c.is_identifier())
                return analysis.tokens.identifier(c.token());
        return 0;
    }

    /* what child c of a container declares of name */
    Declaration declares(SyntaxElement c, uint32_t name, Visible at) const
    {
        Declaration d;
        d.at = at;
        if (c.is(SyntaxKind::AliasDeclaration)) {
            const AliasDeclaration alias(c);
            const SyntaxElement id = alias.identifier();
            if (id && id.is_token() &&
                analysis.tokens.identifier(id.token()) == name) {
                d.kind = Declaration::Kind::Typedef;
                d.type = alias.defining_type_id();
            }
            return d;
        }
        if (!c.is(SyntaxKind::SimpleDeclaration, SyntaxKind::MemberDeclaration))
            return d;
        SyntaxElement specifiers;
        for (SyntaxElement part : c.elements())
            if (part.is(SyntaxKind::DeclSpecifierSeq))
                specifiers = part;
        if (!specifiers)
            return d;
        bool typedef_ = false;
        for (SyntaxElement s : specifiers.elements()) {
            if (s.is(StandardKeyword::Typedef))
                typedef_ = true;
            if (s.is(SyntaxKind::EnumSpecifier, SyntaxKind::ClassSpecifier) &&
                head_name(s) == name) {
                d.kind = Declaration::Kind::Type;
                return d;
            }
        }
        if (typedef_) {
            const DeclaratorParts parts = DeclaratorParts::of_declaration(c);
            if (parts.id && parts.id.is_token() &&
                analysis.tokens.identifier(parts.id.token()) == name) {
                d.kind = Declaration::Kind::Typedef;
                d.type = specifiers;
            }
        }
        return d;
    }

    /* the latest declaration of name visible from v, the innermost first */
    Declaration find(uint32_t name, Visible v) const
    {
        for (size_t level = v.level + 1; level-- > 0;) {
            uint32_t before = levels[level].child;
            if (level == v.level)
                before = v.before;
            for (uint32_t k = before; k-- > 0;) {
                const SyntaxElement c =
                    first_element(levels[level].node.elements(k));
                Declaration d =
                    declares(c, name, {.level = level, .before = k});
                if (d.kind != Declaration::Kind::None)
                    return d;
            }
        }
        return {};
    }

    /* [temp.dep.type]/1: the injected-class-name of the template or of a
       class of its definition */
    bool names_enclosing_class(uint32_t name) const
    {
        bool names = name == injected_name;
        for (const Level &l : levels)
            if (l.node.is(SyntaxKind::ClassSpecifier) &&
                head_name(l.node) == name)
                names = true;
        return names;
    }

    UsingEnumDependence of_entity(sema::Declared e) const
    {
        if (analysis.entity_table[e].enclosing == parameters)
            return UsingEnumDependence::Yes;
        if (analysis.depends_on_template_parameter(
                analysis.entity_table[e].type))
            return UsingEnumDependence::Yes;
        return UsingEnumDependence::No;
    }

    /* the name written at t, found by lookup */
    UsingEnumDependence resolved(TokenIndex t, Visible v)
    {
        const uint32_t name = analysis.tokens.identifier(t);
        const Declaration d = find(name, v);
        if (d.kind == Declaration::Kind::Type)
            return UsingEnumDependence::Yes;
        if (d.kind == Declaration::Kind::Typedef) {
            if (depth >= 32)
                return UsingEnumDependence::Unknown;
            depth++;
            const UsingEnumDependence r = of(d.type, d.at);
            depth--;
            return r;
        }
        if (names_enclosing_class(name))
            return UsingEnumDependence::Yes;
        /* [temp.local]/9: a member of a non-dependent base hides the
           template-parameter's name */
        for (sema::Scope base : bases) {
            const LookupResult in =
                analysis.lookup_qualified(base, name, LookupFilter::Types);
            if (in.entity && !in.ambiguous && !in.unknown)
                return of_entity(in.entity.value());
        }
        ScopedValue in_scope(analysis.current_scope, parameters);
        const LookupResult found =
            analysis.lookup_unqualified(name, LookupFilter::Any);
        /* a non-type template-parameter is an entity of no kind */
        if (!found.ambiguous && !found.entity && found.unknown_entity &&
            analysis.entity_table[found.unknown_entity].enclosing == parameters)
            return UsingEnumDependence::Yes;
        if (found.ambiguous || found.unknown || !found.entity)
            return UsingEnumDependence::Unknown;
        return of_entity(found.entity.value());
    }

    /* [temp.alias]/2: the type an alias template's specialization is */
    UsingEnumDependence alias_specialization(SyntaxRef id)
    {
        ScopedValue in_scope(analysis.current_scope, parameters);
        DiagnosticsSuppressedIf quiet(analysis.diagnostics, true);
        const size_t refusals = analysis.unsupported.size();
        TypeIndex type;
        Qualifiers cv = cv_none;
        const AnalysisResult r =
            analysis.template_type(id, {}, false, type, cv);
        analysis.unsupported.resize(refusals);
        if (r != AnalysisResult::WellFormed)
            return UsingEnumDependence::Unknown;
        return of_specialization(type, cv);
    }

    /* [temp.alias]/2 */
    UsingEnumDependence qualified_specifier(SyntaxRef specifier)
    {
        ScopedValue in_scope(analysis.current_scope, parameters);
        DiagnosticsSuppressedIf quiet(analysis.diagnostics, true);
        const size_t refusals = analysis.unsupported.size();
        const auto named = analysis.enum_named_by_template_id(
            ElaboratedEnumSpecifier(specifier));
        analysis.unsupported.resize(refusals);
        if (named.result() != AnalysisResult::WellFormed)
            return UsingEnumDependence::Unknown;
        return of_specialization(named.value(), cv_none);
    }

    UsingEnumDependence of_specialization(TypeIndex type, Qualifiers cv)
    {
        /* a dependent-looking template-id that only names a type
           ([temp.alias]/2) denotes it */
        for (;;) {
            const struct Type &t = analysis.type_table[type];
            if (t.kind != Type::Kind::Dependent || !t.entity)
                break;
            const QualifiedType expansion =
                analysis.entity_table[t.entity].details().alias_expansion;
            if (!expansion.unqualified())
                break;
            type = expansion.unqualified();
        }
        if (analysis.depends_on_template_parameter(
                QualifiedType::make(type, cv_none)))
            return UsingEnumDependence::Yes;
        return UsingEnumDependence::No;
    }

    UsingEnumDependence template_id(SyntaxRef id, Visible v)
    {
        const SyntaxElement template_name =
            id.simple_template_id().template_name();
        if (!template_name || !template_name.is_token())
            return UsingEnumDependence::Unknown;
        const uint32_t name = analysis.tokens.identifier(template_name.token());
        UsingEnumDependence arguments = UsingEnumDependence::No;
        bool seen_name = false;
        for (SyntaxElement c : id.elements()) {
            if (!seen_name) {
                seen_name = true;
                continue;
            }
            arguments = either(arguments, of(c, v));
        }
        if (names_enclosing_class(name))
            return UsingEnumDependence::Yes;
        ScopedValue in_scope(analysis.current_scope, parameters);
        const LookupResult x =
            analysis.lookup_unqualified(name, LookupFilter::Any);
        Optional<sema::Declared> named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (!named || x.ambiguous)
            return UsingEnumDependence::Unknown;
        /* [temp.dep.type]/9: the template name is a template parameter */
        if (analysis.entity_table[named].enclosing == parameters)
            return UsingEnumDependence::Yes;
        if (analysis.alias_template_of(named))
            return alias_specialization(id);
        if (analysis.class_template_of(named))
            return arguments;
        return UsingEnumDependence::Unknown;
    }

    /* [basic.lookup.qual]/1: q::name<...> names the template in q's
       scope, never one of the same name found unqualified.  Only a
       namespace written as one identifier is resolved; the verdict of a
       specialization of an alias template is then known only when its
       arguments are not dependent ([temp.alias]/2) */
    UsingEnumDependence qualified_template_id(SyntaxElement qualifier,
                                              SyntaxRef id, Visible v)
    {
        const SyntaxElement template_name =
            id.simple_template_id().template_name();
        if (!template_name || !template_name.is_token() ||
            qualifier.size() != 2)
            return UsingEnumDependence::Unknown;
        const SyntaxElement first = first_element(qualifier.elements(0));
        if (!first.is_token() ||
            analysis.tokens[first.token()].kind != TokenKind::Identifier)
            return UsingEnumDependence::Unknown;
        UsingEnumDependence arguments = UsingEnumDependence::No;
        bool seen_name = false;
        for (SyntaxElement c : id.elements()) {
            if (!seen_name) {
                seen_name = true;
                continue;
            }
            arguments = either(arguments, of(c, v));
        }
        ScopedValue in_scope(analysis.current_scope, parameters);
        const LookupResult scope = analysis.lookup_unqualified(
            analysis.tokens.identifier(first.token()), LookupFilter::Any);
        if (!scope.entity || scope.ambiguous || scope.unknown ||
            analysis.entity_table[scope.entity].enclosing == parameters ||
            analysis.entity_table[scope.entity].kind !=
                Entity::Kind::NamespaceEntity)
            return UsingEnumDependence::Unknown;
        const LookupResult x = analysis.lookup_qualified(
            analysis.scope_at(analysis.index_of(scope.entity)),
            analysis.tokens.identifier(template_name.token()),
            LookupFilter::Any);
        if (!x.entity || x.ambiguous || x.unknown)
            return UsingEnumDependence::Unknown;
        if (analysis.alias_template_of(x.entity)) {
            if (arguments == UsingEnumDependence::No)
                return UsingEnumDependence::No;
            return UsingEnumDependence::Unknown;
        }
        if (analysis.class_template_of(x.entity))
            return arguments;
        return UsingEnumDependence::Unknown;
    }

    UsingEnumDependence nested(SyntaxElement qualifier, Visible v)
    {
        UsingEnumDependence r = UsingEnumDependence::No;
        for (SyntaxElement c : qualifier.elements())
            r = either(r, of(c, v));
        return r;
    }

    /* the dependence of the names written in e, in a type or a
       using-enum-declaration's elaborated-enum-specifier */
    UsingEnumDependence of(SyntaxElement e, Visible v)
    {
        if (e.is_token()) {
            if (analysis.tokens[e.token()].kind != TokenKind::Identifier ||
                is_scope_operator_before(e.token()))
                return UsingEnumDependence::No;
            return resolved(e.token(), v);
        }
        if (e.is(SyntaxKind::ElaboratedEnumSpecifier)) {
            bool qualified = false;
            bool template_id = false;
            for (SyntaxElement c : e.elements()) {
                if (c.is(SyntaxKind::NestedNameSpecifier))
                    qualified = true;
                if (c.is(SyntaxKind::SimpleTemplateId))
                    template_id = true;
            }
            if (qualified && template_id) {
                const UsingEnumDependence r = qualified_specifier(SyntaxRef(e));
                if (r != UsingEnumDependence::Unknown)
                    return r;
            }
        }
        if (e.is(SyntaxKind::SimpleTemplateId))
            return template_id(SyntaxRef(e), v);
        if (e.is(SyntaxKind::NestedNameSpecifier))
            return nested(e, v);
        if (e.is(SyntaxKind::TypenameSpecifier)) {
            for (SyntaxElement c : e.elements())
                if (c.is(SyntaxKind::NestedNameSpecifier))
                    return nested(c, v);
            return UsingEnumDependence::Unknown;
        }
        UsingEnumDependence r = UsingEnumDependence::No;
        SyntaxElement held;
        for (SyntaxElement c : e.elements()) {
            if (held && c.is(SyntaxKind::SimpleTemplateId)) {
                r = either(
                    r, either(nested(held, v),
                              qualified_template_id(held, SyntaxRef(c), v)));
                held = SyntaxElement();
                continue;
            }
            if (held)
                r = either(r, of(held, v));
            held = SyntaxElement();
            if (c.is(SyntaxKind::NestedNameSpecifier))
                held = c;
            else
                r = either(r, of(c, v));
        }
        if (held)
            r = either(r, of(held, v));
        return r;
    }
};

/* [impl.clang] where clang reports a using-enum-declaration's name: the unqualified
   name's start, a qualified name's last identifier */
static TokenIndex name_position(SyntaxRef specifier)
{
    TokenIndex at = specifier.first_token() + 1;
    for (SyntaxElement part : specifier.elements())
        if (part.is(SyntaxKind::NestedNameSpecifier))
            at = part.end_token();
    return at;
}

/*
 * [enum.udecl]/1: "The elaborated-enum-specifier shall not name a dependent
 * type": an error of the template's definition, whatever its arguments
 * ([temp.res]/8; clang's "using-enum cannot name a dependent type"), so
 * diagnosed with the definition at the start of the name, and not again by
 * an instantiation.  n is the definition's members or body, parameters the
 * scope of the template-parameters, injected the class template's name (0
 * for a function template), bases the base-clause.  Each using-enum-declaration
 * is judged.
 */
void SemanticAnalysis::dependent_using_enum(SyntaxRef n, sema::Scope parameters,
                                            uint32_t injected,
                                            SyntaxRef base_clause)
{
    UsingEnumProbe probe{
        .analysis = *this, .parameters = parameters, .injected_name = injected};
    /* [temp.local]/9: the non-dependent bases */
    if (base_clause) {
        ScopedValue in_scope(current_scope, parameters);
        for (TokenIndex t = base_clause.first_token();
             t < base_clause.end_token(); t++) {
            if (tokens[t].kind != TokenKind::Identifier ||
                SyntaxElement::from_token(t - 1).is(
                    PreprocessingOpOrPunc::ColonColon))
                continue;
            /* a base-specifier is resolved as a unit: A::B::C names C in
               B in A ([basic.lookup.qual]/1), not the identifiers apart */
            TokenIndex last = t;
            while (SyntaxElement::from_token(last + 1).is(
                       PreprocessingOpOrPunc::ColonColon) &&
                   tokens[last + 2].kind == TokenKind::Identifier)
                last += 2;
            if (SyntaxElement::from_token(last + 1).is(
                    PreprocessingOpOrPunc::Less) ||
                SyntaxElement::from_token(last + 1).is(
                    PreprocessingOpOrPunc::ColonColon)) {
                t = last;
                /* the arguments of a base template-id name no base */
                if (SyntaxElement::from_token(last + 1).is(
                        PreprocessingOpOrPunc::Less)) {
                    uint32_t angle = 0;
                    for (t = last + 1; t < base_clause.end_token(); t++) {
                        const SyntaxElement p = SyntaxElement::from_token(t);
                        if (p.is(PreprocessingOpOrPunc::Less))
                            angle++;
                        if (p.is(PreprocessingOpOrPunc::Greater))
                            angle--;
                        if (p.is(PreprocessingOpOrPunc::GreaterGreater))
                            angle -= 2;
                        if (angle == 0 || angle > 1000)
                            break;
                    }
                }
                continue;
            }
            LookupFilter filter = LookupFilter::Any;
            if (last == t)
                filter = LookupFilter::Types;
            LookupResult b = lookup_unqualified(tokens.identifier(t), filter);
            for (TokenIndex q = t + 2; q <= last && b.entity; q += 2) {
                if (b.unknown || b.ambiguous ||
                    entity_table[b.entity].enclosing == parameters ||
                    (entity_table[b.entity].kind !=
                         Entity::Kind::NamespaceEntity &&
                     entity_table[b.entity].kind != Entity::Kind::ClassType)) {
                    b = LookupResult();
                    break;
                }
                b = lookup_qualified(scope_at(index_of(b.entity)),
                                     tokens.identifier(q), LookupFilter::Any);
            }
            t = last;
            if (b.entity && !b.unknown && !b.ambiguous &&
                entity_table[b.entity].enclosing != parameters &&
                entity_table[b.entity].kind == Entity::Kind::ClassType &&
                entity_table[b.entity].defined)
                probe.bases.append(scope_at(index_of(b.entity)));
        }
    }
    probe.levels.append({.node = n});
    while (!probe.levels.empty()) {
        UsingEnumProbe::Level &top = probe.levels.back();
        if (top.child >= top.node.size()) {
            probe.levels.resize(probe.levels.size() - 1);
            if (!probe.levels.empty())
                probe.levels.back().child++;
            continue;
        }
        const SyntaxElement c = first_element(top.node.elements(top.child));
        if (c.is_token()) {
            top.child++;
            continue;
        }
        if (!c.is(SyntaxKind::UsingEnumDeclaration)) {
            probe.levels.append({.node = c});
            continue;
        }
        const SyntaxRef u = c;
        const size_t level = probe.levels.size() - 1;
        const uint32_t child = top.child;
        top.child++;
        if (u.size() != 3 || !first_element(u.elements(1))
                                  .is(SyntaxKind::ElaboratedEnumSpecifier))
            continue;
        const SyntaxRef specifier = first_element(u.elements(1));
        const UsingEnumDependence dependence =
            probe.of(specifier, {.level = level, .before = child});
        if (dependence != UsingEnumDependence::Yes)
            continue;
        const TokenIndex at = name_position(specifier);
        (void)recovered_error_at(
            at,
            "the elaborated-enum-specifier of a using-enum-declaration "
            "shall not name a dependent type",
            "enum.udecl");
        reported_definition_errors.append(at);
    }
}

} // namespace cplusplus
