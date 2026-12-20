/*
 * qualified-lookup.cpp: [basic.lookup.qual] Qualified name lookup.
 *
 *     nested-name-specifier:
 *         ::
 *         type-name ::
 *         namespace-name ::
 *         decltype-specifier ::
 *         nested-name-specifier identifier ::
 *         nested-name-specifier template_opt simple-template-id ::
 *
 * Of these, the global namespace's ::, and identifiers naming a namespace,
 * a class, an enumeration or a typedef-name of one; a template-id or a
 * decltype-specifier is refused.
 */
#include "qualified-lookup.h"

namespace cplusplus::sema2
{

Optional<Declaration> qualified_lookup(QualifiedRegion region, Name name)
{
    if (region.enumeration) {
        if (auto enumerator = region.enumeration->enumerator(name))
            return *enumerator;
        return none_value;
    }
    return region.scope->find(name);
}

/* the region a declaration found before a :: nominates */
static Optional<QualifiedRegion> region_of(Declaration found)
{
    if (auto n = found.as_namespace())
        return QualifiedRegion{.scope = n->members()};
    if (auto c = found.as_class())
        return QualifiedRegion{.scope = c->members()};
    if (auto e = found.as_enumeration())
        return QualifiedRegion{.enumeration = *e};
    if (auto aliased = found.as_type_alias()) {
        if (auto c = aliased->as_class())
            return QualifiedRegion{.scope = c->members()};
        if (auto e = aliased->as_enumeration())
            return QualifiedRegion{.enumeration = *e};
    }
    return none_value;
}

Analysed<QualifiedRegion> nested_name_specifier(Context &context,
                                                NestedNameSpecifier written)
{
    ScratchFrame<SyntaxElement> names(context.scratch);
    syntax::NestedNameParts parts =
        syntax::nested_name_components(written, &names);
    if (!parts.plain)
        return context.not_yet(written, "basic.lookup.qual",
                               "a nested-name-specifier of a template-id or "
                               "a decltype-specifier");
    QualifiedRegion region;
    if (parts.global)
        region.scope = context.global_scope();
    for (SyntaxElement id : names) {
        Name name = context.name(id);
        Optional<Declaration> found;
        /* [basic.lookup.qual]/1: the first name is looked up as an
           unqualified one, "only namespaces, types, and templates whose
           specializations are types" considered */
        if (!region.scope && !region.enumeration)
            found = context.unqualified_lookup(name).first();
        else if (region.enumeration)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      name);
        else
            found = qualified_lookup(region, name);
        if (!found)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "use of undeclared identifier '{}'",
                                      name);
        /* [temp.dep.type]/1: a class template's own name inside it */
        if (found->scope().is_template_parameters() || found->as_template())
            return context.not_yet(id, "temp.dep.type",
                                   "a nested-name-specifier naming a "
                                   "template");
        auto next = region_of(*found);
        if (!next)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      name);
        region = *next;
    }
    return region;
}

} // namespace cplusplus::sema2
