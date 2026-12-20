/*
 * access.cpp: [class.access] Member access control (new: the old sema
 * checked no access; friends and base classes come with their rules).
 */
#include "access.h"

namespace cplusplus::sema2
{

/* [class.access]/1: "A member of a class can be private; that is, its
   name can be used only by members and friends of the class in which it is
   declared.  protected; that is, its name can be used only by members and
   friends of the class in which it is declared, by classes derived from
   that class, and by their friends"; [class.access.nest]/1: "A nested
   class is a member and as such has the same access rights as any other
   member."  Used by a member: from within the class's region (a member
   function's body is in it).  (sema2 has neither friends nor base classes
   yet: a class that declares either is refused.) */
Checked AccessRules::accessible(SyntaxElement at, Declaration member)
{
    MemberAccess access = member.member_access();
    if (access == MemberAccess::Public)
        return done;
    Scope region = member.scope();
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
        if (*s == region)
            return done;
    const char *spelled = "private";
    if (access == MemberAccess::Protected)
        spelled = "protected";
    Failed failed =
        context.ill_formed(at, "class.access", "'{}' is a {} member of '{}'",
                           member.name(), spelled, *region.owner());
    if (member.access_written())
        context.note(member.where(), "declared {} here", spelled);
    else
        context.note(member.where(), "implicitly declared {} here", spelled);
    return failed;
}

Checked AccessRules::accessible(SyntaxElement at, LookupEntry found)
{
    return accessible(at, found.introduction());
}

Checked AccessRules::accessible_found(SyntaxElement at,
                                      const LookupResult &found)
{
    auto entry = found.first_entry();
    if (!entry || entry->target().as_function())
        return done;
    return accessible(at, *entry);
}

} // namespace cplusplus::sema2
