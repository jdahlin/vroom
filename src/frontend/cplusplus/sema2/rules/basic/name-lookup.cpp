/*
 * name-lookup.cpp: [basic.lookup.unqual] and [namespace.def]/7, see
 * name-lookup.h.
 */
#include "name-lookup.h"
#include "../../model/namespace.h"

namespace cplusplus::sema2
{

/* [basic.lookup.unqual]/1: the scopes from the current one outward, the
   first that has a declaration of the name ([basic.lookup]/1: lookup stops
   there), each with its inline namespace set */
Analysed<LookupResult> NameLookup::unqualified(Name name, SyntaxElement at)
{
    for (Optional<Scope> region = context.scope(); region;
         region = region->enclosing()) {
        auto found = in_scope(*region, name, at);
        if (!found)
            return found.failure();
        if (!found->empty())
            return found;
    }
    return LookupResult();
}

/* [namespace.def]/7: "Members of an inline namespace can be used in most
   respects as though they were members of the enclosing namespace."; "The
   inline namespace set of N is the transitive closure of all inline
   namespaces in N."  (a scope without an inline namespace, nearly every
   one, is searched alone) */
Analysed<LookupResult> NameLookup::in_scope(Scope region, Name name,
                                            SyntaxElement at)
{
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
Checked NameLookup::inline_namespace_set(Scope region, Name name,
                                         SyntaxElement at,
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

} // namespace cplusplus::sema2
