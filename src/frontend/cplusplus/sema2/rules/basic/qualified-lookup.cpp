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

Optional<Declaration> QualifiedRegion::lookup(Name name) const
{
    if (kind_ == Kind::Enumeration) {
        if (auto enumerator = owner_->as_enumeration()->enumerator(name))
            return *enumerator;
        return none_value;
    }
    return scope->find(name);
}

/* [namespace.qual]/2: "Let S'(X, m) be the set of all declarations of m in
   X and the inline namespace set of X ([namespace.def]) ... If S'(X, m) is
   not empty, S(X, m) is S'(X, m); otherwise, S(X, m) is the union of
   S(Ni, m) for all namespaces Ni nominated by using-directives in X and its
   inline namespace set" (sema2 has no using-directive yet) */
Analysed<LookupResult> QualifiedNameRules::lookup(QualifiedRegion region,
                                                  Name name, SyntaxElement at)
{
    /* [class.qual], [dcl.enum]/11: a class's members, an enumeration's
       enumerators (no inline namespaces) */
    if (region.kind() == QualifiedRegion::Kind::Class)
        return context.lookup_in(region.members(), name);
    if (region.kind() == QualifiedRegion::Kind::Enumeration) {
        auto enumerator = region.lookup(name);
        if (!enumerator)
            return LookupResult();
        return context.lookup_in(enumerator->scope(), name);
    }
    Scope x = region.members();
    LookupResult here = context.lookup_in(x, name);
    Optional<Declaration> found = here.first();
    if (Checked inline_set = inline_namespace_set(x, name, at, found);
        !inline_set)
        return inline_set.failure();
    if (!found || (here.first() && *found == *here.first()))
        return here;
    return context.lookup_in(found->scope(), name);
}

/* [namespace.def]/7: "The inline namespace set of N is the transitive
   closure of all inline namespaces in N."  Declarations of the name in
   more than one of N and the namespaces of its set (an overload set
   across namespaces, or [namespace.qual]/3's ambiguity) are not
   analysed yet */
Checked QualifiedNameRules::inline_namespace_set(Scope x, Name name,
                                                 SyntaxElement at,
                                                 Optional<Declaration> &found)
{
    for (Declaration member : x) {
        auto inner = member.as_namespace();
        if (!inner || !inner->is_inline())
            continue;
        Scope members = inner->members();
        if (auto here = members.find(name)) {
            if (found)
                return context.not_yet(at, "namespace.qual",
                                       "a name declared in more than one "
                                       "namespace of an inline namespace "
                                       "set");
            found = here;
        }
        if (Checked deeper = inline_namespace_set(members, name, at, found);
            !deeper)
            return deeper;
    }
    return done;
}

/* the region a declaration found before a :: nominates */
static Optional<QualifiedRegion> region_of(Declaration found)
{
    if (auto n = found.as_namespace())
        return QualifiedRegion::of_namespace(*n);
    if (auto c = found.as_class())
        return QualifiedRegion::of_class(*c);
    if (auto e = found.as_enumeration())
        return QualifiedRegion::of_enumeration(*e);
    /* (a typedef-name of a class or enumeration: the same region) */
    if (auto aliased = found.as_type_alias()) {
        if (auto c = aliased->as_class())
            return QualifiedRegion::of_class(*c);
        if (auto e = aliased->as_enumeration())
            return QualifiedRegion::of_enumeration(*e);
    }
    return none_value;
}

/* [basic.lookup.qual]/1: the unqualified lookup of a nested-name-specifier's
   first name, which finds what may precede `::` and goes on past a
   variable or function of the name (a local `int E` hides no enumeration
   `E` there) */
static Optional<Declaration> qualifier_lookup(Context &context, Name name)
{
    Optional<Declaration> first;
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        auto found = region->find(name);
        if (!found)
            continue;
        if (!first)
            first = found;
        if (found->as_namespace() || found->as_class() ||
            found->as_enumeration() || found->as_type_alias() ||
            found->as_template() || found->as_template_parameter())
            return found;
    }
    return first;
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
    Optional<QualifiedRegion> region;
    if (parts.global)
        region = QualifiedRegion::global(context.global_scope());
    for (SyntaxElement id : names) {
        Name name = context.name(id);
        Optional<Declaration> found;
        /* [basic.lookup.qual]/1: the first name is looked up as an
           unqualified one, "only namespaces, types, and templates whose
           specializations are types" considered */
        if (!region)
            found = qualifier_lookup(context, name);
        else if (region->kind() == QualifiedRegion::Kind::Enumeration)
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' is not a class, namespace, or "
                                      "enumeration",
                                      name);
        else {
            auto in = QualifiedNameRules(context).lookup(*region, name, id);
            if (!in)
                return in.failure();
            found = in->first();
        }
        if (!found && region)
            return not_found_in(context, id, *region, "member");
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
        /* clang: "'x' is not a class, namespace, or enumeration", a
           typedef-name's type after it, and where a variable or function
           was declared */
        if (!next && found->as_type_alias())
            return context.ill_formed(id, "basic.lookup.qual",
                                      "'{}' (aka '{}') is not a class, "
                                      "namespace, or enumeration",
                                      name, *found->as_type_alias());
        if (!next) {
            Failed failed = context.ill_formed(id, "basic.lookup.qual",
                                               "'{}' is not a class, "
                                               "namespace, or enumeration",
                                               name);
            context.note(found->where(), "'{}' declared here", name);
            return failed;
        }
        region = *next;
    }
    /* (a nested-name-specifier is :: or names one at least) */
    return *region;
}

Failed not_found_in(Context &context, SyntaxElement id, QualifiedRegion region,
                    const char *what)
{
    Name name = context.name(id);
    Optional<Declaration> owner = region.owner();
    if (!owner)
        return context.ill_formed(id, "basic.lookup.qual",
                                  "no {} named '{}' in the global namespace",
                                  what, name);
    if (region.kind() == QualifiedRegion::Kind::Namespace)
        return context.ill_formed(id, "basic.lookup.qual",
                                  "no {} named '{}' in namespace '{}'", what,
                                  name, *owner);
    /* (by its declaration: an enumeration is named in its own
       enumerator-list, before it has a type) */
    return context.ill_formed(id, "basic.lookup.qual",
                              "no {} named '{}' in '{}'", what, name, *owner);
}

} // namespace cplusplus::sema2
