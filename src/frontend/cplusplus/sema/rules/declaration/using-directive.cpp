/*
 * using-directive.cpp: [namespace.udir] Using directive and
 * [namespace.alias] Namespace alias.
 */
module;

module cplusplus;

import :internal;
import :rules_declaration;
import :model;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
{

/* [basic.lookup.udir]/1: "In a using-directive or
   namespace-alias-definition, during the lookup for a namespace-name or
   for a name in a nested-name-specifier only namespace names are
   considered." (clang's words when there is none) */
static Analysed<Namespace> namespace_name(Context &context,
                                          NestedNameSpecifier qualifier,
                                          SyntaxElement identifier)
{
    Name name = context.name(identifier);
    Analysed<LookupResult> found{LookupResult()};
    if (qualifier) {
        auto region = nested_name_specifier(context, qualifier);
        if (!region)
            return region.failure();
        if (region->kind() != QualifiedRegion::Kind::Class &&
            region->kind() != QualifiedRegion::Kind::Enumeration)
            found = QualifiedNameRules(context).lookup(
                *region, name, identifier, LookupFor::Namespace);
    } else {
        found = NameLookup(context, LookupFor::Namespace)
                    .unqualified(name, identifier);
    }
    if (!found)
        return found.failure();
    /* [impl.clang]: `using namespace std;` before any declaration of it */
    if (found->empty() && !qualifier && name == context.name_of("std"))
        return context.std_namespace(context.location(identifier));
    if (found->empty())
        return context.ill_formed(identifier, "namespace.udir",
                                  "expected namespace name");
    if (Checked usable =
            available(context, context.location(identifier), *found->first());
        !usable)
        return usable.failure();
    return *found->first()->as_namespace();
}

/*
 * [namespace.udir]/1:
 *
 *     using-directive:
 *         attribute-specifier-seq_opt using namespace nested-name-specifier_opt namespace-name ;
 */
Checked UsingRules::using_directive(UsingDirective written)
{
    if (!attributes(context, written.attribute_specifier_seq(),
                    AttributeSubject::Namespace))
        return context.refused_quietly();
    /* ([ext:gnu_attributes]: those after the name) */
    ScratchFrame<SyntaxElement> specifiers(context.scratch);
    syntax::gnu_attribute_specifiers(written, &specifiers);
    for (SyntaxElement e : specifiers)
        if (!attributes(context, e, AttributeSubject::Namespace))
            return context.refused_quietly();
    auto nominated = namespace_name(context, written.nested_name_specifier(),
                                    written.identifier());
    if (!nominated)
        return nominated.failure();
    context.nominate(*nominated, context.location(written));
    return done;
}

/*
 * [namespace.alias]/1:
 *
 *     namespace-alias-definition:
 *         namespace identifier = qualified-namespace-specifier ;
 *
 * /2: "The identifier in a namespace-alias-definition is a synonym for the
 * name of the namespace denoted by the qualified-namespace-specifier and
 * becomes a namespace-alias."
 */
Checked UsingRules::namespace_alias_definition(NamespaceAliasDefinition written)
{
    SyntaxElement identifier = syntax::namespace_alias(written);
    NestedNameSpecifier qualifier;
    if (auto named = written.qualified_namespace_specifier())
        qualifier = named.nested_name_specifier();
    auto target =
        namespace_name(context, qualifier, syntax::aliased_namespace(written));
    if (!target)
        return target.failure();
    Name name = context.name(identifier);
    LookupResult here = context.declarations_here(name);
    if (!here.empty() || context.scope().class_or_enumeration(name)) {
        /* /3: "In a declarative region, a namespace-alias-definition can be
           used to redefine a namespace-alias declared in that declarative
           region to refer only to the namespace to which it already
           refers." */
        auto first = here.first();
        if (first && *first == Declaration(*target))
            return done;
        if (first && first->as_namespace())
            return context.ill_formed(identifier, "namespace.alias",
                                      "redefinition of '{}' as an alias for a "
                                      "different namespace",
                                      name);
        return context.ill_formed(identifier, "namespace.alias",
                                  "redefinition of '{}' as different kind of "
                                  "symbol",
                                  name);
    }
    context.declare_using(context.location(identifier), *target, name);
    return done;
}

/*
 * [namespace.unnamed]/1:
 *
 *     unnamed-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt { namespace-body }
 *
 * a namespace unique of the translation unit, nominated by a
 * using-directive where it is defined, and its body
 */
void DeclarationRules::unnamed_namespace_definition(
    UnnamedNamespaceDefinition written)
{
    if (!attributes(context, syntax::unnamed_namespace_attributes(written),
                    AttributeSubject::Namespace))
        return;
    /* [basic.link]/4: "An unnamed namespace or a namespace declared directly or
       indirectly within an unnamed namespace has internal linkage", which
       [module.interface]/3 exports no name of (clang's words) */
    if (context.exports())
        context.ill_formed(written, "module.interface",
                           "anonymous namespaces cannot be exported");
    bool inline_ = syntax::namespace_is_inline(written);
    Scope here = context.scope();
    /* "all occurrences of unique in a translation unit are replaced by the
       same identifier": the one its scope nominated before */
    Optional<Namespace> extended;
    for (auto cursor = here.first_directive(); cursor;) {
        Namespace nominated = context.next_directive(cursor);
        if (nominated.is_unnamed() && nominated.scope() == here &&
            context.sees(nominated))
            extended = nominated;
    }
    if (extended && inline_ && !extended->is_inline()) {
        context.ill_formed(written, "namespace.def",
                           "a namespace that is not inline extended as "
                           "inline");
        return;
    }
    if (!extended) {
        extended = context.declare_namespace(context.location(written), Name(0),
                                             inline_);
        context.nominate(*extended, context.location(written));
    } else {
        context.declared_again(*extended, context.location(written));
    }
    namespace_body(*extended, syntax::namespace_declarations(written));
}

} // namespace cplusplus::sema

} // extern "C++"
