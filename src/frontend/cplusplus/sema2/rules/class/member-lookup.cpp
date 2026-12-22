/*
 * member-lookup.cpp: [class.member.lookup] Member name lookup, see
 * member-lookup.h.  No virtual base classes yet: each base class
 * subobject is its own.
 */
#include "member-lookup.h"

namespace cplusplus::sema2
{

/* [class.member.lookup]/7: "If the name of an overloaded function is
   unambiguously found, overload resolution also takes place before access
   control.  Ambiguities can often be resolved by qualifying a name with
   its class name": a non-static member (a data member or a non-static
   member function) found in more than one subobject of its class; a
   static member, a type or an enumerator is not ambiguous so
   ([class.member.lookup]/note: "A static member, a nested type or an
   enumerator defined in a base class T can unambiguously be found even if
   an object has more than one base class subobject of type T") */
static bool any_non_static(const LookupResult &found)
{
    bool non_static = false;
    for (Declaration d : found) {
        auto f = d.as_function();
        non_static =
            non_static || d.as_data_member() || (f && f->object_class());
    }
    return non_static;
}

/* [class.member.lookup]/4: "If C contains a declaration of the name f,
   the declaration set contains every declaration of f declared in C";
   /5: "Otherwise (i.e., C does not contain a declaration of f or the
   resulting declaration set is empty), S(f,C) is initially empty.
   Calculate the lookup set for f in each direct base class subobject
   Bi, and merge each such lookup set S(f,Bi) in turn into S(f,C)"; /6:
   merging: an empty set is replaced; the same declaration set from other
   subobjects joins them; another is "ambiguous" */
Analysed<ClassLookup> MemberLookupRules::lookup(Class c, Name name, Location at)
{
    auto found = lookup_set(c, name, at);
    if (!found || found->found.empty())
        return found;
    ClassLookup named = *found;
    named.found.name_in(c);
    return named;
}

Analysed<ClassLookup> MemberLookupRules::lookup_set(Class c, Name name,
                                                    Location at)
{
    LookupResult here = context.lookup_in(c.members(), name);
    if (!here.empty())
        return ClassLookup{.found = here, .in = c};
    /* [class.pre]/2: "The class-name is also inserted into the scope of
       the class itself; this is known as the injected-class-name." */
    if (c.name() == name)
        return ClassLookup{.found = LookupResult::injected_class_name(c),
                           .in = c};
    ClassLookup merged;
    for (BaseClass base : c.bases()) {
        auto from = lookup_set(base.base, name, at);
        if (!from)
            return from.failure();
        /* [class.pre]/2: "The class-name is also inserted into the scope
           of the class itself; this is known as the injected-class-name." */
        if (from->found.empty() && Declaration(base.base).name() == name)
            from = ClassLookup{.found = context.lookup_of(base.base),
                               .in = base.base};
        if (from->found.empty())
            continue;
        if (!merged.in) {
            merged = *from;
            continue;
        }
        if (Declaration(*merged.in) == Declaration(*from->in))
            continue;
        /* [temp.local]/4: an ambiguity only when a type is named */
        auto one = merged.in->specialization();
        auto two = from->in->specialization();
        if (merged.found.is_injected() && from->found.is_injected() && one &&
            two && Declaration(one->of()) == Declaration(two->of())) {
            merged.found.also_injected(*from->in);
            continue;
        }
        Failed failed = context.ill_formed(
            at, "class.member.lookup",
            "member '{}' found in multiple base classes of different types",
            name);
        context.note(merged.found.first()->where(),
                     "member found by ambiguous name lookup");
        context.note(from->found.first()->where(),
                     "member found by ambiguous name lookup");
        return failed;
    }
    /* /6.2: the same declarations in several subobjects of one class */
    if (merged.in && c.find_base(*merged.in).count > 1 &&
        any_non_static(merged.found))
        return context.ill_formed(
            at, "class.member.lookup",
            "non-static member '{}' found in multiple base-class subobjects "
            "of type '{}'",
            name, Declaration(*merged.in));
    return merged;
}

} // namespace cplusplus::sema2
