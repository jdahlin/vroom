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
    if (!current_scope.namespace_scope() || defining_class ||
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
    TokenIndex abi_tag;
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
            /* (abi_tag: of the names that have a member class's type,
               [abi:mangle.abi-tag]; visibility: its members' [impl.clang]; internal_linkage is
               ignored, clang's "only applies to variables, functions, and
               classes") */
            GnuAttributeSet g;
            VTRY(r, gnu_attribute_specifier(c, g));
            g.gnu_flags = g.gnu_flags.without(GnuFlag::InternalLinkage);
            if (g.gnu_flags.without(gnu_visibility_flags | GnuFlag::AbiTag) ||
                g.aligned || g.section)
                return not_supported_because(
                    n, "dcl.attr",
                    "a GNU attribute on a namespace that has an effect");
            if (g.abi_tag)
                abi_tag = g.abi_tag;
            g.gnu_flags = g.gnu_flags.without(GnuFlag::AbiTag);
            if (g.gnu_flags)
                namespace_visibility = g.gnu_flags;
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
    sema::Scope scope = as_scope(current_scope).value();
    for (const Component &x : components) {
        Optional<sema::Namespace> extended;
        Optional<sema::Declared> prior;
        if (x.name) {
            /* the name looked up in the namespace and its inline namespace
               set */
            LookupResult found =
                lookup_in_namespace(scope, x.name, LookupFilter::Any);
            prior = find_declared(scope, x.name);
            const Optional<sema::Namespace> reached =
                as_namespace(index_of(found.entity));
            if (!prior && reached && reached->name() == x.name &&
                reached->enclosing().in_inline_namespace_set_of(scope))
                prior = found.entity;
        } else {
            for (const UsingDirectiveRecord &u : using_directives)
                if (u.scope == scope && !entity_table[u.nominated].name &&
                    entity_table[u.nominated].enclosing == scope)
                    prior = declared_or_none(u.nominated);
        }
        if (prior) {
            if (entity_table[prior].kind == Entity::Kind::None)
                return not_supported_because(
                    n, "basic.scope.declarative",
                    "a namespace name held by an unanalysed declaration");
            /* [basic.scope.declarative]/4: "Given a set of declarations in
               a single declarative region, each of which specifies the same
               unqualified name, they shall all refer to the same entity, or
               all refer to functions and function templates": the name is
               something else's, or a namespace-alias ([namespace.def]/2:
               "but not a namespace-alias") */
            extended = as_namespace(index_of(prior));
            if (!extended || extended->name() != x.name)
                return ill_formed_at_token(
                    x.at,
                    "declarations of the same name in a declarative region "
                    "shall all refer to the same entity, or all to functions",
                    "basic.scope.declarative");
            /* [namespace.def]/5 */
            if (x.inline_ && !extended->inline_namespace())
                return ill_formed_at_token(
                    x.at,
                    "the inline keyword may be used on a "
                    "namespace-definition that extends a namespace only if "
                    "it was previously used on the namespace-definition "
                    "that initially declared the namespace-name",
                    "namespace.def");
        } else {
            extended = declare_namespace(x.name, scope, x.inline_);
        }
        const sema::Namespace entered = extended.value();
        entity_table.add_declaration(entered, n);
        scope = as_scope(entered).value();
    }
    /* (clang and GCC ignore it on a namespace that is not inline) */
    if (abi_tag && entity_table[scope].inline_)
        entity_table[scope].abi_tag = abi_tag;
    if (namespace_visibility) {
        entity_table[scope].gnu_flags -= gnu_visibility_flags;
        entity_table[scope].gnu_flags |= namespace_visibility;
        if (namespace_visibility.any(gnu_symbol_visibility_flags))
            tokens.attributed_namespace(n.first_token(), n.end_token());
    }
    ScopedValue<sema::Scope> in_namespace(current_scope, scope);
    /* claims about the expressions of a declaration are placed after it,
       in its namespace */
    ScopedValue claims(claim_scope, scope);
    declaration_seq_in(n);
    current_declaration = n;
    return AnalysisResult::WellFormed;
}

/* [namespace.def]/7: whether this is scope or an element of its inline
   namespace set, reached from it through inline namespaces alone */
bool sema::Scope::in_inline_namespace_set_of(Scope scope) const
{
    Scope at = *this;
    while (at != scope && at.inline_namespace())
        at = at.parent();
    return at == scope;
}

/* a namespace not declared before in scope; an unnamed or inline one is
   nominated by it ([namespace.unnamed]/1, [namespace.def]/7) */
sema::Namespace SemanticAnalysis::declare_namespace(uint32_t name,
                                                    sema::Scope scope,
                                                    bool is_inline)
{
    const sema::NamespaceDeclaration made = new_namespace(name, scope);
    if (is_inline)
        made.declare_inline();
    made.define();
    /* [basic.link]/4: "An unnamed namespace or a namespace declared
       directly or indirectly within an unnamed namespace has internal
       linkage.  All other namespaces have external linkage." */
    made.declare_linkage(Entity::Linkage::External);
    if (made.scope().within_unnamed_namespace())
        made.declare_linkage(Entity::Linkage::Internal);
    if (name)
        entity_table.bind(scope, name, made);
    if (!name || is_inline)
        nominate(scope, made, {});
    return made;
}

/* [namespace.udir]/2: the names of nominated can be used in scope */
void SemanticAnalysis::nominate(sema::Scope scope, sema::Namespace nominated,
                                TokenIndex at)
{
    UsingDirectiveRecord u;
    u.scope = scope;
    u.nominated = nominated;
    u.at = at;
    using_directives.append(u);
    entity_table[scope].has_using_directive = true;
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
                                                 sema::Namespace &n)
{
    LookupResult found;
    if (qualifier) {
        VTRY_VALUE(scope, nested_name_specifier(qualifier));
        if (!is_namespace(declared_or_none(scope.entity)))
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
    const Optional<sema::Namespace> denoted =
        as_namespace(index_of(found.entity));
    if (!denoted)
        return not_supported_because(at, "basic.lookup.udir",
                                     "a name that finds no namespace");
    used(name, index_of(found.entity));
    n = denoted.value();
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
    sema::Scope scope = current_scope;
    /* until the directive is analysed, what it makes visible is not
       known */
    auto unknown = [&](AnalysisResult r) {
        if (r != AnalysisResult::WellFormed)
            note_unknown_scope(scope);
        return r;
    };
    if (defining_class)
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
    sema::Namespace nominated;
    AnalysisResult r = named_namespace(n, qualifier, name, nominated);
    if (r != AnalysisResult::WellFormed)
        return unknown(r);
    for (const UsingDirectiveRecord &u : using_directives)
        if (u.scope == scope && u.nominated == nominated)
            return AnalysisResult::WellFormed;
    nominate(as_scope(scope).value(), nominated, n.first_token());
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
    if (defining_class || n.size() < 4 ||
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
    sema::Namespace nominated;
    VTRY(r, named_namespace(n, qualifier, name, nominated));
    sema::Scope scope = current_scope;
    uint32_t alias_name = tokens.identifier(alias);
    Optional<sema::Declared> prior = find_declared(scope, alias_name);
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
bool sema::Scope::std_namespace() const
{
    if (is_global() || !namespace_scope() || !parent().is_global())
        return false;
    const SemanticAnalysis &analysis = current_analysis();
    return analysis.named(analysis.declared_of(id), "std");
}

bool SemanticAnalysis::named(sema::Declared e, const char *text) const
{
    if (!entity_table[e].name)
        return false;
    size_t length = 0;
    const char *spelling =
        tokens.files.identifiers.spelling(entity_table[e].name - 1, &length);
    return length == strlen(text) && !memcmp(spelling, text, length);
}

} // namespace cplusplus
