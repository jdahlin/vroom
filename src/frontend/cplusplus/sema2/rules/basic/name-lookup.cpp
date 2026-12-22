/*
 * name-lookup.cpp: [basic.lookup.unqual] and [namespace.def]/7, see
 * name-lookup.h.
 */
#include "name-lookup.h"
#include "../../model/namespace.h"
#include "../class/member-lookup.h"

namespace cplusplus::sema2
{

/* [basic.lookup.unqual]/1: the scopes from the current one outward, the
   first that has a declaration of the name ([basic.lookup]/1: lookup stops
   there), each with its inline namespace set */
Analysed<LookupResult> NameLookup::unqualified(Name name, Location at)
{
    /* [basic.scope.param]/1: it hides what the scopes around declare */
    bool parameter = false;
    bool outside = false;
    uint32_t position = 0;
    for (Name declared : context.parameter_names) {
        if (position++ < context.outside_parameter_names)
            outside = outside || declared == name;
        else
            parameter = parameter || declared == name;
    }
    if (parameter)
        return context.not_yet(at, "basic.scope.param",
                               "a function parameter named in a trailing "
                               "requires-clause");
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        /* /10: "a name used in the function declarator and not part
           of a template-argument in the declarator-id is first looked up in the
           scope of the member function's class" (clang: of a namespace's
           function, in the namespace) */
        if (context.friend_declarator &&
            context.friend_declarator->granting == *region) {
            auto first = in_scope(context.friend_declarator->region, name, at);
            if (!first || !first->empty())
                return first;
        }
        auto found = in_scope(*region, name, at);
        if (!found)
            return found.failure();
        if (!found->empty())
            return found;
        /* (the parameter is around the lambda-expression) */
        auto owner = region->owner();
        if (outside && owner && owner->as_class() &&
            owner->as_class()->is_closure())
            return context.not_yet(at, "basic.scope.param",
                                   "a parameter's name before the body");
    }
    /* [impl.sema2]: a name whose declaration was refused */
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing())
        if (context.refused(*region, name))
            return context.refused_quietly();
    return LookupResult();
}

/* [namespace.def]/7: "Members of an inline namespace can be used in most
   respects as though they were members of the enclosing namespace."; "The
   inline namespace set of N is the transitive closure of all inline
   namespaces in N."  (a scope without an inline namespace, nearly every
   one, is searched alone) */
Analysed<LookupResult> NameLookup::in_scope(Scope region, Name name,
                                            Location at)
{
    /* [class.member.lookup]: a class's scope, its bases' too */
    if (auto owner = region.owner())
        if (auto class_ = owner->as_class()) {
            auto found = MemberLookupRules(context).lookup(*class_, name, at);
            if (!found)
                return found.failure();
            return found->found;
        }
    LookupResult here = context.lookup_in(region, name);
    if (!region.has_inline_namespaces())
        return here;
    Optional<Declaration> found = here.first();
    if (Checked set = inline_namespace_set(region, name, at, found); !set)
        return set.failure();
    if (!found)
        return here;
    return context.lookup_in(found->scope(), name);
}

/* the declaration of `name` in `region`'s inline namespace set, into
   `found`: declarations of it in more than one of N and the namespaces of
   its set (an overload set across namespaces, or [namespace.qual]/3's
   ambiguity) are not analysed yet */
Checked NameLookup::inline_namespace_set(Scope region, Name name, Location at,
                                         Optional<Declaration> &found)
{
    for (Declaration member : region) {
        auto inner = member.as_namespace();
        if (!inner || !inner->is_inline())
            continue;
        Scope members = inner->members();
        if (auto here = members.find(name)) {
            if (found)
                return context.not_yet(
                    at, "namespace.def",
                    "a name declared in more than one namespace "
                    "of an inline namespace set");
            found = here;
        }
        if (members.has_inline_namespaces())
            if (Checked deeper = inline_namespace_set(members, name, at, found);
                !deeper)
                return deeper;
    }
    return done;
}

/* [basic.lookup.argdep]/2: "If an associated namespace is an inline
   namespace ([namespace.def]), its enclosing namespace is also included in
   the set.  If an associated namespace directly contains inline
   namespaces, those inline namespaces are also included in the set." */
void NameLookup::associated_namespace(Scope region, ScratchFrame<Scope> &set)
{
    for (Scope known : set)
        if (known == region)
            return;
    set.append(region);
    if (region.has_inline_namespaces())
        for (Declaration d : region)
            if (auto inner = d.as_namespace(); inner && inner->is_inline())
                associated_namespace(inner->members(), set);
    if (auto owner = region.owner())
        if (auto namespace_ = owner->as_namespace();
            namespace_ && namespace_->is_inline())
            associated_namespace(*region.enclosing(), set);
}

} // namespace cplusplus::sema2
