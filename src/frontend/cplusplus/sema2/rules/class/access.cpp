/*
 * access.cpp: [class.access] Member access control (new: the old sema
 * checked no access), with the friends of [class.friend].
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
   function's body is in it); by a friend ([class.friend]/1): from a
   function the class befriends, or from the region of a class it
   befriends ([class.friend]/2).  (Not yet: a protected member named
   from a derived class, [class.protected].) */
/* [class.derived]/2: `base` is a direct or indirect base class of
   `derived` */
static bool derives_from(Class derived, Class base)
{
    uint32_t found = 0;
    for (BaseClass direct : derived.bases())
        found += static_cast<uint32_t>(direct.base == base ||
                                       derives_from(direct.base, base));
    return found != 0;
}

bool AccessRules::is_accessible(Declaration member, bool derived)
{
    MemberAccess access = member.member_access();
    if (access == MemberAccess::Public)
        return true;
    Scope region = member.scope();
    auto granting = region.owner()->as_class();
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing()) {
        if (*s == region)
            return true;
        auto owner = s->owner();
        if (!owner)
            continue;
        if (granting && context.is_friend(*granting, *owner))
            return true;
        /* [class.protected]: a protected member of a base, from a class
           derived from it */
        auto inner = owner->as_class();
        if (derived && granting && inner && access == MemberAccess::Protected &&
            derives_from(*inner, *granting))
            return true;
    }
    auto function = context.enclosing_function();
    return granting && function && context.is_friend(*granting, *function);
}

void AccessRules::declared_here(Declaration member, MemberAccess access)
{
    const char *spelled = "private";
    if (access == MemberAccess::Protected)
        spelled = "protected";
    if (member.access_written())
        context.note(member.where(), "declared {} here", spelled);
    else
        context.note(member.where(), "implicitly declared {} here", spelled);
}

Checked AccessRules::accessible(SyntaxElement at, Declaration member)
{
    if (is_accessible(member, false))
        return done;
    MemberAccess access = member.member_access();
    const char *spelled = "private";
    if (access == MemberAccess::Protected)
        spelled = "protected";
    Failed failed =
        context.ill_formed(at, "class.access", "'{}' is a {} member of '{}'",
                           member.name(), spelled, *member.scope().owner());
    declared_here(member, access);
    return failed;
}

template <typename At>
Checked AccessRules::destructor_access(At at, Class c, Destroyed what)
{
    auto destructor = c.destructor();
    if (!destructor || is_accessible(*destructor, what == Destroyed::Base))
        return done;
    MemberAccess access = destructor->member_access();
    const char *spelled = "private";
    if (access == MemberAccess::Protected)
        spelled = "protected";
    /* (clang's messages) */
    Failed failed{};
    switch (what) {
    case Destroyed::Variable:
        failed = context.ill_formed(at, "class.dtor",
                                    "variable of type '{}' has {} destructor",
                                    Declaration(c), spelled);
        break;
    case Destroyed::Field:
        failed = context.ill_formed(at, "class.dtor",
                                    "field of type '{}' has {} destructor",
                                    Declaration(c), spelled);
        break;
    case Destroyed::Base:
        failed = context.ill_formed(at, "class.dtor",
                                    "base class '{}' has {} destructor",
                                    Declaration(c), spelled);
        break;
    }
    declared_here(*destructor, access);
    return failed;
}

Checked AccessRules::destructor_accessible(SyntaxElement at, Class c,
                                           Destroyed what)
{
    return destructor_access(at, c, what);
}

Checked AccessRules::destructor_accessible(Location at, Class c, Destroyed what)
{
    return destructor_access(at, c, what);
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
