/*
 * access.cpp: [class.access] Member access control (new: the old sema
 * checked no access), with the friends of [class.friend].
 */
#include "access.h"

#include "../template/templates.h"

#include <algorithm>

namespace cplusplus::sema2
{

/* the class whose region `s` is */
static Optional<Class> scope_class(Scope s)
{
    if (auto owner = s.owner())
        return owner->as_class();
    return none_value;
}

/* the class `member` is a member of: its scope's, or the class an
   unscoped enumeration's enumerator is a member of ([class.mem]/4) */
static Optional<Class> member_class(Declaration member)
{
    for (Optional<Scope> s = member.scope(); s; s = s->enclosing())
        if (auto owner = scope_class(*s))
            return owner;
    return none_value;
}

AccessRules::Site AccessRules::here() const
{
    return {.scope = context.scope(),
            .function = context.enclosing_function(),
            .template_ = context.access_as};
}

/* [temp.friend]/1: a friend template befriends its specializations */
static bool befriends(Class n, Declaration d)
{
    if (n.is_friend(d))
        return true;
    Optional<Specialization> made;
    if (auto c = d.as_class())
        made = c->specialization();
    else if (auto f = d.as_function())
        made = f->specialization();
    return made && n.is_friend(made->of());
}

/* [class.access]/1: "A member of a class can be private; that is, its
   name can be used only by members and friends of the class in which it is
   declared."  Used by a member: from within the class's region (a member
   function's body is in it; [class.access.nest]/1: "A nested class is a
   member and as such has the same access rights as any other member.");
   by a friend ([class.friend]/1): from a function the class befriends, or
   from the region of a class it befriends ([class.friend]/2) */
bool AccessRules::in_member_or_friend(const Site &r, Class n) const
{
    if (within_member_or_friend(r.scope, n))
        return true;
    if (r.template_ && befriends(n, *r.template_))
        return true;
    /* (an instantiated member's body is analysed in its template's scope,
       but the function is the specialization's) */
    return r.function && (befriends(n, *r.function) ||
                          within_member_or_friend(r.function->scope(), n));
}

bool AccessRules::within_member_or_friend(Optional<Scope> from, Class n)
{
    Scope region = n.members();
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        if (*s == region)
            return true;
        if (auto owner = s->owner(); owner && befriends(n, *owner))
            return true;
    }
    return false;
}

/* [class.access.base]/1: "If a class is declared to be a base class
   ([class.derived]) for another class using the public access specifier,
   the public members of the base class are accessible as public members
   of the derived class and protected members of the base class are
   accessible as protected members of the derived class." (and so on for
   protected and private: the more restrictive of the two; a private
   member of the base is no member of the derived class's to name) */
Optional<MemberAccess> AccessRules::as_member_of(Class n, Class owner,
                                                 MemberAccess declared)
{
    if (Declaration(n) == Declaration(owner))
        return declared;
    Optional<MemberAccess> best;
    for (BaseClass edge : n.bases()) {
        auto inner = as_member_of(edge.base, owner, declared);
        if (!inner || *inner == MemberAccess::Private)
            continue;
        MemberAccess access = std::max(*inner, edge.access);
        if (!best || access < *best)
            best = access;
    }
    return best;
}

/* [class.access.base]/5.1-5.3: "m as a member of N is public, or" ...
   "m as a member of N is private, and R occurs in a member or friend of
   class N, or" ... "m as a member of N is protected, and R occurs in a
   member or friend of class N, or in a member of a class P derived from
   N, where m as a member of P is public, private, or protected, or";
   [class.protected]/1:
   then through an object of P (or of a class derived from it) */
bool AccessRules::granted(const Site &r, MemberAccess access, Class n,
                          Optional<Class> object) const
{
    if (access == MemberAccess::Public || in_member_or_friend(r, n))
        return true;
    if (access != MemberAccess::Protected)
        return false;
    if (within_derived(r.scope, n, object))
        return true;
    return r.function && within_derived(r.function->scope(), n, object);
}

/* [class.access.base]/4, [class.protected]/1: `from` is in a member of a
   class P derived from `n`, `object` a P */
bool AccessRules::within_derived(Optional<Scope> from, Class n,
                                 Optional<Class> object)
{
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        auto p = scope_class(*s);
        if (!p || !p->derives_from(n) || *s != p->members())
            continue;
        if (!object || Declaration(*object) == Declaration(*p) ||
            object->derives_from(*p))
            return true;
    }
    return false;
}

/* [class.access.base]/5: "The access to a member is affected by the class
   in which the member is named.  This naming class is the class in which
   the member name was looked up and found."; 5.4:
   "there exists a base class B of N that is accessible at R, and m is
   accessible at R when named in class B" */
bool AccessRules::named_accessible(const Site &r, Declaration member,
                                   Class naming, Optional<Class> object) const
{
    auto class_ = member_class(member);
    if (!class_)
        return true;
    Class owner = *class_;
    auto access = as_member_of(naming, owner, member.member_access());
    if (access && granted(r, *access, naming, object))
        return true;
    uint32_t through = 0;
    for (BaseClass edge : naming.bases()) {
        bool reaches = Declaration(edge.base) == Declaration(owner) ||
                       edge.base.derives_from(owner);
        through += static_cast<uint32_t>(
            reaches && granted(r, edge.access, naming, Optional<Class>()) &&
            named_accessible(r, member, edge.base, object));
    }
    return through != 0;
}

/* [class.access.base]/4: "A base class B of N is accessible at R, if" ...
   "an invented public member of B would be a public member of N, or" ...
   "R occurs in a member or friend of class N, and an invented public
   member of B would be a private or protected member of N, or" ... "R
   occurs in a member or friend of a class P derived from N, and an
   invented public member of B would be a private or protected member of
   P, or" ... "there exists a class S such that B is a base class of S
   accessible at R and S is a base class of N accessible at R." */
bool AccessRules::is_base_accessible(const Site &r, Class derived,
                                     Class base) const
{
    auto invented = as_member_of(derived, base, MemberAccess::Public);
    if (invented && granted(r, *invented, derived, Optional<Class>()))
        return true;
    uint32_t through = 0;
    for (BaseClass edge : derived.bases())
        through += static_cast<uint32_t>(
            edge.base.derives_from(base) &&
            granted(r, edge.access, derived, Optional<Class>()) &&
            is_base_accessible(r, edge.base, base));
    return through != 0;
}

static const char *spelled(MemberAccess access)
{
    if (access == MemberAccess::Protected)
        return "protected";
    if (access == MemberAccess::Private)
        return "private";
    return "public";
}

/* (clang's note: the base-specifier on the way from `naming` to `owner`
   that is not public) */
void AccessRules::constrained_here(Class naming, Class owner)
{
    for (BaseClass edge : naming.bases()) {
        if (Declaration(edge.base) != Declaration(owner) &&
            !edge.base.derives_from(owner))
            continue;
        if (edge.access != MemberAccess::Public) {
            context.note(edge.where, "constrained by {} inheritance here",
                         spelled(edge.access));
            return;
        }
        constrained_here(edge.base, owner);
        return;
    }
}

void AccessRules::declared_here(Declaration member, MemberAccess access)
{
    if (member.access_written())
        context.note(member.where(), "declared {} here", spelled(access));
    else
        context.note(member.where(), "implicitly declared {} here",
                     spelled(access));
}

Checked AccessRules::accessible(Location at, Declaration member)
{
    auto owner = member_class(member);
    if (!owner)
        return done;
    return accessible(at, member, *owner);
}

Checked AccessRules::accessible(Location at, Declaration member, Class naming)
{
    MemberAccess declared = member.member_access();
    Class owner = *member_class(member);
    if (declared == MemberAccess::Public &&
        Declaration(naming) == Declaration(owner))
        return done;
    if (context.access_exempt)
        return done;
    /* [class.protected]/1: of a non-static member through its object */
    Optional<Class> object;
    Declaration target = LookupEntry(member).target();
    auto function = target.as_function();
    if (target.as_data_member() || (function && function->object_class()))
        object = naming;
    if (named_accessible(here(), member, naming, object))
        return done;
    if (context.defer_access) {
        context.deferred_access.append(
            {.at = at, .member = member, .naming = naming});
        return done;
    }
    auto access = as_member_of(naming, owner, declared);
    if (access && declared == MemberAccess::Protected &&
        *access == MemberAccess::Protected &&
        Declaration(naming) == Declaration(owner)) {
        /* (accessible from a derived class, but not through this object) */
        for (Optional<Scope> s = context.scope(); s; s = s->enclosing()) {
            auto p = scope_class(*s);
            if (!p || !p->derives_from(owner))
                continue;
            Failed failed = context.ill_formed(
                at, "class.protected", "'{}' is a protected member of '{}'",
                member.name(), Declaration(owner));
            context.note(member.where(),
                         "can only access this member on an object of type "
                         "'{}'",
                         Declaration(*p));
            return failed;
        }
    }
    MemberAccess effective = MemberAccess::Private;
    if (access)
        effective = *access;
    /* (clang: a constructor is called, not named) */
    Optional<Failed> reported;
    if (member.name().is_constructor())
        reported = context.ill_formed(at, "class.access",
                                      "calling a {} constructor of class '{}'",
                                      spelled(effective), Declaration(owner));
    else
        reported = context.ill_formed(
            at, "class.access", "'{}' is a {} member of '{}'", member.name(),
            spelled(effective), Declaration(owner));
    Failed failed = *reported;
    /* (clang's note: the member's own access when it is private in its
       class, else the inheritance that constrains it) */
    if (Declaration(naming) == Declaration(owner) ||
        declared == MemberAccess::Private) {
        declared_here(member, declared);
        return failed;
    }
    constrained_here(naming, owner);
    context.note(member.where(), "member is declared here");
    return failed;
}

Checked AccessRules::base_accessible(Location at, Class derived, Class base)
{
    if (is_base_accessible(here(), derived, base))
        return done;
    auto invented = as_member_of(derived, base, MemberAccess::Public);
    MemberAccess effective = MemberAccess::Private;
    if (invented)
        effective = *invented;
    /* (clang's) */
    Failed failed = context.ill_formed(at, "class.access.base",
                                       "cannot cast '{}' to its {} base "
                                       "class '{}'",
                                       Declaration(derived), spelled(effective),
                                       Declaration(base));
    for (BaseClass edge : derived.bases())
        if (Declaration(edge.base) == Declaration(base) &&
            edge.access != MemberAccess::Public) {
            context.note(edge.where, "declared {} here", spelled(edge.access));
            return failed;
        }
    constrained_here(derived, base);
    return failed;
}

bool AccessRules::subobject_member_usable(Class of, Declaration member,
                                          bool base)
{
    Class owner = *member_class(member);
    Optional<Class> object;
    if (!base)
        object = owner;
    return named_accessible({.scope = of.members(), .function = {}}, member,
                            owner, object);
}

template <typename At>
Checked AccessRules::destructor_access(At at, Class c, Destroyed what)
{
    auto destructor = c.destructor();
    /* [class.protected]/1 does not apply to destructors of base class
       subobjects: no object expression names them */
    Optional<Class> object;
    if (what != Destroyed::Base)
        object = c;
    if (auto provided = c.provided_destructor())
        if (Checked used = TemplateRules(context).use(*provided); !used)
            return used;
    if (!destructor || named_accessible(here(), *destructor, c, object))
        return done;
    MemberAccess access = destructor->member_access();
    const char *spelled_access = spelled(access);
    /* (clang's messages) */
    Failed failed{};
    switch (what) {
    case Destroyed::Variable:
        failed = context.ill_formed(at, "class.dtor",
                                    "variable of type '{}' has {} destructor",
                                    Declaration(c), spelled_access);
        break;
    case Destroyed::Field:
        failed = context.ill_formed(at, "class.dtor",
                                    "field of type '{}' has {} destructor",
                                    Declaration(c), spelled_access);
        break;
    case Destroyed::Base:
        failed = context.ill_formed(at, "class.dtor",
                                    "base class '{}' has {} destructor",
                                    Declaration(c), spelled_access);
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

Checked AccessRules::accessible_found(Location at, const LookupResult &found)
{
    auto entry = found.first_entry();
    if (!entry || entry->target().as_function())
        return done;
    Optional<Class> naming;
    if (auto in = found.named_in())
        naming = in->as_class();
    if (!found.is_injected()) {
        if (naming)
            return accessible(at, entry->introduction(), *naming);
        return accessible(at, entry->introduction());
    }
    /* (a public member of the class it names) */
    Class named = *entry->target().as_class();
    if (!naming || Declaration(*naming) == Declaration(named) ||
        context.access_exempt || is_base_accessible(here(), *naming, named))
        return done;
    auto access = as_member_of(*naming, named, MemberAccess::Public);
    Failed failed = context.ill_formed(
        at, "class.access", "'{}' is a {} member of '{}'", named.name(),
        spelled(access.value_or(MemberAccess::Private)), Declaration(named));
    constrained_here(*naming, named);
    context.note(named.where(), "member is declared here");
    return failed;
}

Checked AccessRules::injected_unambiguous(SyntaxElement at,
                                          const LookupResult &found)
{
    auto other = found.other_injected();
    if (!other)
        return done;
    Declaration first = *found.first();
    Failed failed = context.ill_formed(
        at, "class.member.lookup",
        "member '{}' found in multiple base classes of different types",
        first.name());
    context.note(first.where(), "member found by ambiguous name lookup");
    context.note(other->where(), "member found by ambiguous name lookup");
    return failed;
}

} // namespace cplusplus::sema2
