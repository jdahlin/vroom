/*
 * namespace-definition.cpp: [namespace.def] Namespace definition.
 *
 *     namespace-definition:
 *             named-namespace-definition
 *             unnamed-namespace-definition
 *             nested-namespace-definition
 *
 *     named-namespace-definition:
 *             inline_opt namespace attribute-specifier-seq_opt identifier { namespace-body }
 *
 *     unnamed-namespace-definition:
 *             inline_opt namespace attribute-specifier-seq_opt { namespace-body }
 *
 *     nested-namespace-definition:
 *             namespace enclosing-namespace-specifier :: inline_opt identifier { namespace-body }
 *
 *     enclosing-namespace-specifier:
 *             identifier
 *             enclosing-namespace-specifier :: inline_opt identifier
 *
 *     namespace-body:
 *             declaration-seq_opt
 *
 * namespace-body passes its declaration-seq through.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [namespace.def]/2: "In a named-namespace-definition, the identifier is
 * the name of the namespace.  If the identifier, when looked up, refers to
 * a namespace-name (but not a namespace-alias) that was introduced in the
 * namespace in which the named-namespace-definition appears or that was
 * introduced in a member of the inline namespace set of that namespace, the
 * namespace-definition extends the previously-declared namespace.
 * Otherwise, the identifier is introduced as a namespace-name into the
 * declarative region in which the named-namespace-definition appears."
 * /9: "A nested-namespace-definition with an enclosing-namespace-specifier
 * E, identifier I and namespace-body B is equivalent to" namespace E {
 * inline_opt namespace I { B } } "where the optional inline is present if
 * and only if the identifier I is preceded by inline."
 *
 * [namespace.def]/5: "The inline keyword may be used on a
 * namespace-definition that extends a namespace only if it was previously
 * used on the namespace-definition that initially declared the
 * namespace-name for that namespace."  /7: "Members of an inline namespace
 * can be used in most respects as though they were members of the enclosing
 * namespace.  Specifically, ... a using-directive that names the inline
 * namespace is implicitly inserted into the enclosing namespace as for an
 * unnamed namespace".
 *
 * [namespace.unnamed]/1: "An unnamed-namespace-definition behaves as if it
 * were replaced by"
 *     inline_opt namespace unique { }
 *     using namespace unique ;
 *     namespace unique { namespace-body }
 * "where inline appears if and only if it appears in the
 * unnamed-namespace-definition and all occurrences of unique in a
 * translation unit are replaced by the same identifier, and this identifier
 * differs from all other identifiers in the translation unit."
 *
 * The declarations of the namespace-body are analysed one by one, each a
 * declaration of its own in semantic_analysis::declarations: the definition
 * itself has a record only when it is not well-formed.
 */
AnalysisResult SemanticAnalysis::namespace_definition(SyntaxRef n)
{
    /* [namespace.def]/1 (the grammar): a namespace-definition is a
       declaration of a namespace-body or the translation unit */
    if (!is_namespace(walk_state.current_scope) || walk_state.defining_class ||
        function_state.active)
        return not_supported_because(
            n, "namespace.def",
            "a namespace definition outside namespace scope");
    struct Component {
        uint32_t name = 0;
        TokenIndex at = 0;
        bool inline_ = false;
    };
    OwnedArray<Component> components;
    bool inline_next = false;
    bool body = false;
    GnuFlags namespace_visibility;
    /* the tokens before the '{': inline, namespace, the names and ::, and
       those of an enclosing-namespace-specifier */
    OwnedArray<SyntaxElement> head;
    for (SyntaxElement c : n.elements()) {
        if (body)
            break;
        if (c.is(SyntaxKind::EnclosingNamespaceSpecifier)) {
            for (auto child : c.elements())
                head.append(child);
            continue;
        }
        if (c.is(SyntaxKind::GnuAttributeSpecifier)) {
            /* GNU attributes that change nothing a namespace's members
               get (abi_tag: clang writes no tag of a namespace's for its members) */
            /* (visibility: its members' [impl.clang]) */
            GnuAttributeSet g;
            VTRY(r, gnu_attribute_specifier(c, g));
            if (g.flags.without(gnu_visibility_flags | GnuFlag::AbiTag) ||
                g.aligned || g.section)
                return not_supported_because(
                    n, "dcl.attr",
                    "a GNU attribute on a namespace that has an effect");
            if (g.flags)
                namespace_visibility = g.flags;
            continue;
        }
        if (!c.is_token()) {
            /* an attribute-specifier-seq: [namespace.def]/1 lets one
               follow namespace or the name; one that changes nothing
               vcc generates (clang warns where it does not apply, as
               nodiscard on a namespace) is passed over */
            if (attributes_without_effect(c))
                continue;
            return not_supported_because(
                n, "dcl.attr",
                "an attribute on a namespace that has an effect");
        }
        if (c.is(PreprocessingOpOrPunc::LeftBrace))
            body = true;
        else
            head.append(c);
    }
    if (!body)
        return not_supported_because(n, "namespace.def",
                                     "a namespace definition with no body");
    for (SyntaxElement c : head) {
        if (!c.is_token())
            return not_supported_because(
                n, "namespace.def", "a namespace head part that is no token");
        const Token &t = tokens[c.token()];
        if (t.kind == TokenKind::Identifier) {
            Component x;
            x.name = tokens.identifier(c.token());
            x.at = c.token();
            x.inline_ = inline_next;
            inline_next = false;
            components.append(x);
            continue;
        }
        if (syntax_parser.keyword_of(t) == StandardKeyword::Inline)
            inline_next = true;
    }
    if (components.empty()) {
        Component unnamed;
        unnamed.at = n.first_token();
        unnamed.inline_ = inline_next;
        components.append(unnamed);
    }
    EntityIndex scope = walk_state.current_scope;
    for (const Component &x : components) {
        EntityIndex e = 0;
        if (x.name) {
            /* the name looked up in the namespace and its inline namespace
               set */
            LookupResult found =
                lookup_in_namespace(scope, x.name, LookupFilter::Any);
            e = entity_table.find(scope, x.name);
            if (!e && found.entity &&
                entity_table[found.entity].kind ==
                    Entity::Kind::NamespaceEntity &&
                entity_table[found.entity].name == x.name) {
                /* introduced in a member of the inline namespace set: its
                   namespace is reached from scope through inline
                   namespaces alone */
                EntityIndex y = entity_table[found.entity].enclosing;
                while (y != scope && y && entity_table[y].inline_)
                    y = entity_table[y].enclosing;
                if (y == scope)
                    e = found.entity;
            }
        } else {
            for (const UsingDirectiveRecord &u : using_directives)
                if (u.scope == scope && !entity_table[u.nominated].name &&
                    entity_table[u.nominated].enclosing == scope)
                    e = u.nominated;
        }
        if (e) {
            const Entity &prior = entity_table[e];
            if (prior.kind == Entity::Kind::None)
                return not_supported_because(
                    n, "basic.scope.declarative",
                    "a namespace name held by an unanalysed declaration");
            /* [basic.scope.declarative]/4: "Given a set of declarations in
               a single declarative region, each of which specifies the same
               unqualified name, they shall all refer to the same entity, or
               all refer to functions and function templates": the name is
               something else's, or a namespace-alias ([namespace.def]/2:
               "but not a namespace-alias") */
            if (prior.kind != Entity::Kind::NamespaceEntity ||
                prior.name != x.name)
                return ill_formed_at_token(
                    x.at,
                    "declarations of the same name in a declarative region "
                    "shall all refer to the same entity, or all to functions",
                    "basic.scope.declarative");
            /* [namespace.def]/5 */
            if (x.inline_ && !prior.inline_)
                return ill_formed_at_token(
                    x.at,
                    "the inline keyword may be used on a "
                    "namespace-definition that extends a namespace only if "
                    "it was previously used on the namespace-definition "
                    "that initially declared the namespace-name",
                    "namespace.def");
        } else {
            e = entity_table.make(Entity::Kind::NamespaceEntity, x.name, scope);
            Entity &made = entity_table[e];
            made.inline_ = x.inline_;
            made.defined = true;
            /* [basic.link]/4: "An unnamed namespace or a namespace declared
               directly or indirectly within an unnamed namespace has
               internal linkage.  All other namespaces have external
               linkage." */
            made.linkage_of_name = Entity::Linkage::External;
            if (within_unnamed_namespace(e))
                made.linkage_of_name = Entity::Linkage::Internal;
            if (x.name)
                entity_table.bind(scope, x.name, e);
            if (!x.name || x.inline_) {
                UsingDirectiveRecord u;
                u.scope = scope;
                u.nominated = e;
                using_directives.append(u);
                entity_table[scope].has_using_directive = true;
            }
        }
        entity_table.add_declaration(e, n);
        scope = e;
    }
    if (namespace_visibility) {
        entity_table[scope].gnu_flags -= gnu_visibility_flags;
        entity_table[scope].gnu_flags |= namespace_visibility;
    }
    ScopedValue in_namespace(walk_state.current_scope, scope);
    /* claims about the expressions of a declaration are placed after it,
       in its namespace */
    ScopedValue claims(claim_scope, scope);
    declaration_seq_in(n);
    walk_state.current_declaration = n;
    return AnalysisResult::WellFormed;
}

/*
 * [basic.lookup.udir]/1: "In a using-directive or
 * namespace-alias-definition, during the lookup for a namespace-name or for
 * a name in a nested-name-specifier only namespace names are considered."
 * The namespace the name denotes ([namespace.alias]/2: a namespace-alias
 * is "a synonym for the name of the namespace" it was defined to).
 */
AnalysisResult SemanticAnalysis::named_namespace(SyntaxRef at,
                                                 SyntaxRef qualifier,
                                                 TokenIndex name,
                                                 EntityIndex &n)
{
    LookupResult found;
    if (qualifier) {
        VTRY_VALUE(scope, nested_name_specifier(qualifier));
        if (!is_namespace(scope.entity))
            return not_supported_because(
                at, "basic.lookup.udir",
                "a namespace name qualified by something not a namespace");
        found = lookup_in_namespace(scope.entity, tokens.identifier(name),
                                    LookupFilter::Namespaces);
    } else {
        found = lookup_unqualified(tokens.identifier(name),
                                   LookupFilter::Namespaces);
    }
    if (found.ambiguous)
        return ill_formed_at_token(name,
                                   "a name found in two different namespaces "
                                   "whose declarations do not declare the "
                                   "same entity is ill-formed",
                                   "namespace.udir");
    /* one not found may be a namespace a declaration analysis has no
       rules for declares */
    if (!found.entity ||
        entity_table[found.entity].kind != Entity::Kind::NamespaceEntity)
        return not_supported_because(at, "basic.lookup.udir",
                                     "a name that finds no namespace");
    used(name, found.entity);
    n = found.entity;
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.udir]/1: "A using-directive shall not appear in class scope,
 * but may appear in namespace scope or in block scope."  /2: "A
 * using-directive specifies that the names in the nominated namespace can
 * be used in the scope in which the using-directive appears after the
 * using-directive."  /3: "A using-directive does not add any members to
 * the declarative region in which it appears."  The directive is recorded
 * with its scope; unqualified and qualified lookup use it
 * (basic/name-lookup.cpp).
 */
AnalysisResult SemanticAnalysis::using_directive(UsingDirective n)
{
    EntityIndex scope = walk_state.current_scope;
    /* until the directive is analysed, what it makes visible is not
       known */
    auto unknown = [&](AnalysisResult r) {
        if (r != AnalysisResult::WellFormed)
            note_unknown_scope(scope);
        return r;
    };
    if (walk_state.defining_class)
        return unknown(not_supported_because(n, "namespace.udir",
                                             "a using-directive in a class"));
    SyntaxRef qualifier = 0;
    TokenIndex name = 0;
    for (auto c : n.elements()) {
        if (c.is(SyntaxKind::NestedNameSpecifier)) {
            qualifier = c;
            continue;
        }
        if (!c.is_token())
            /* an attribute-specifier-seq */
            return unknown(not_supported_because(
                n, "dcl.attr", "an attribute on a using-directive"));
        if (c.is_identifier())
            name = c.token();
    }
    if (!name)
        return unknown(not_supported_because(
            n, "namespace.udir", "a using-directive with no namespace name"));
    EntityIndex nominated = 0;
    AnalysisResult r = named_namespace(n, qualifier, name, nominated);
    if (r != AnalysisResult::WellFormed)
        return unknown(r);
    for (const UsingDirectiveRecord &u : using_directives)
        if (u.scope == scope && u.nominated == nominated)
            return AnalysisResult::WellFormed;
    UsingDirectiveRecord u;
    u.scope = scope;
    u.nominated = nominated;
    u.at = n.first_token();
    using_directives.append(u);
    entity_table[scope].has_using_directive = true;
    return AnalysisResult::WellFormed;
}

/*
 * [namespace.alias]/1: "A namespace-alias-definition declares an alternate
 * name for a namespace"; /2: "The identifier in a
 * namespace-alias-definition is a synonym for the name of the namespace
 * denoted by the qualified-namespace-specifier and becomes a
 * namespace-alias."  /3: "In a declarative region, a
 * namespace-alias-definition can be used to redefine a namespace-alias
 * declared in that declarative region to refer only to the namespace to
 * which it already refers."  A name of the region that is something else's
 * is [basic.scope.declarative]/4's.  The alias is the namespace bound under
 * another name in the scope.
 */
AnalysisResult
SemanticAnalysis::namespace_alias_definition(NamespaceAliasDefinition n)
{
    if (walk_state.defining_class || n.size() < 4 ||
        !first_element(n.elements(1)).is_identifier())
        return not_supported_because(
            n, "namespace.alias",
            "a namespace alias in a class or of unexpected shape");
    TokenIndex alias = first_element(n.elements(1)).token();
    SyntaxRef qualifier = 0;
    TokenIndex name = 0;
    SyntaxElement named = first_element(n.elements(3));
    if (named.is(SyntaxKind::QualifiedNamespaceSpecifier)) {
        if (named.size() != 2 ||
            !first_element(named.elements())
                 .is(SyntaxKind::NestedNameSpecifier) ||
            !first_element(named.elements(1)).is_token())
            return not_supported_because(
                n, "namespace.alias",
                "a qualified namespace specifier of unexpected shape");
        qualifier = first_element(named.elements());
        name = first_element(named.elements(1)).token();
    } else if (named.is_token() && named.is_identifier()) {
        name = named.token();
    } else {
        return not_supported_because(
            n, "namespace.alias",
            "a namespace alias of something that is no name");
    }
    EntityIndex nominated = 0;
    VTRY(r, named_namespace(n, qualifier, name, nominated));
    EntityIndex scope = walk_state.current_scope;
    uint32_t alias_name = tokens.identifier(alias);
    EntityIndex prior = entity_table.find(scope, alias_name);
    if (prior) {
        if (entity_table[prior].kind == Entity::Kind::None)
            return not_supported_because(
                n, "basic.scope.declarative",
                "an alias name held by an unanalysed declaration");
        if (prior == nominated)
            /* /3: the alias again; (or the namespace's own name in its
               scope, which [ext.clang] clang accepts too) */
            return AnalysisResult::WellFormed;
        /* [basic.scope.declarative]/4: "they shall all refer to the same
           entity, or all refer to functions and function templates" */
        return ill_formed_at_token(alias,
                                   "declarations of the same name in a "
                                   "declarative region shall all refer to "
                                   "the same entity, or all to functions",
                                   "basic.scope.declarative");
    }
    entity_table.bind(scope, alias_name, nominated);
    return AnalysisResult::WellFormed;
}

/* the declarations between the braces of a namespace-definition */
void SemanticAnalysis::declaration_seq_in(SyntaxRef container)
{
    for (auto child : container.elements())
        for (auto d : child.declaration_seq().declarations())
            /* each declaration records its own result (analysed_declaration) */
            (void)declaration(d);
}

/* [namespace.std]/1: "the namespace std" of the global namespace */
bool SemanticAnalysis::std_namespace(EntityIndex scope) const
{
    const Entity &n = entity_table[scope];
    return scope && n.kind == Entity::Kind::NamespaceEntity && !n.enclosing &&
           named(scope, "std");
}

bool SemanticAnalysis::named(EntityIndex e, const char *text) const
{
    if (!entity_table[e].name)
        return false;
    size_t length = 0;
    const char *spelling =
        tokens.pp.identifier_spelling(entity_table[e].name - 1, &length);
    return length == strlen(text) && !memcmp(spelling, text, length);
}

} // namespace cplusplus
