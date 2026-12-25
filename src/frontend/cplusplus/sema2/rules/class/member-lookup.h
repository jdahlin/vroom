/*
 * member-lookup.h: [class.member.lookup] Member name lookup
 * (doc/PLAN-sema2.md): a name in a class's scope, then in its base
 * classes', and the class whose declarations were found.  Every lookup
 * of a member's name (E1.E2, a qualified-id, an unqualified name in a
 * member) goes through it.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"
#include "../../model/index-set.h"

namespace cplusplus::sema2
{

class NameLookup;

/* [class.member.lookup]/3: the declaration set of a lookup in a class, and
   the class of the subobjects it was found in (none when empty); `shared`:
   those are one subobject in (or that is) a virtual base of this class */
struct ClassLookup {
    LookupResult found;
    Optional<Class> in;
    Optional<Class> shared;
};

class MemberLookupRules
{
  public:
    /* `by`: the lookup that considers only some declarations, the others
       hiding no base's ([basic.lookup.elab]/1: "ignoring any non-type
       names") */
    explicit MemberLookupRules(Context &context,
                               Optional<const NameLookup &> by = none_value)
        : context(context), by(by)
    {
    }
    /* [class.member.lookup]/4-/7: S(name, c); an ambiguous result is an
       error at `at` */
    Analysed<ClassLookup> lookup(Class c, Name name, Location at);
    /* ... for a using-declarator, which may name what a using_if_exists one
       did not find */
    Analysed<ClassLookup> introduced(Class c, Name name, Location at);
    Analysed<ClassLookup> lookup(Class c, Name name, SyntaxElement at)
    {
        return lookup(c, name, context.location(at));
    }

  private:
    struct LookupSet;
    static bool is_hidden(const LookupSet &set, uint32_t hidden);
    /* `shared`: the virtual base classes searched, whose subobjects are in
       a set to be merged already ([class.mi]/4: each is one) */
    void lookup_set(Class c, Name name, LookupSet &set,
                    IndexSet<DeclarationIndex> &shared);
    Context &context;
    Optional<const NameLookup &> by;
};

} // namespace cplusplus::sema2
