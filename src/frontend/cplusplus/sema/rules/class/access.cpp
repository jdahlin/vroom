/*
 * access.cpp: [class.access] Member access control (new: the old sema
 * checked no access), with the friends of [class.friend].
 */
module;

#include <algorithm>
#include <ranges>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_class;
import :rules_expression;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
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
    for (Optional<Scope> s = member.scope(); s; s = s->enclosing()) {
        if (auto owner = scope_class(*s))
            return owner;
        /* (a local entity, or a namespace's, is no member) */
        if (s->is_block() || s->kind() == ScopeKind::Namespace)
            return none_value;
    }
    return none_value;
}

DeferredAccessCheck::DeferredAccessCheck(Context &context)
    : context(context), used_by(context.used_by, {}),
      deferring(context.defer_access, true),
      first(context.head_access.value_or(context.deferred_access.size())),
      own(context.deferred_access.size())
{
    context.head_access = none_value;
}

void DeferredAccessCheck::collected()
{
    deferring.end();
}

void DeferredAccessCheck::waived()
{
    collected();
    context.deferred_access.resize(own);
}

DeferredAccessCheck::~DeferredAccessCheck()
{
    collected();
    AccessRules(context).check_deferred(first);
}

bool DeferredAccessCheck::empty() const
{
    return context.deferred_access.size() == first;
}

void AccessRules::check_deferred(uint32_t first)
{
    OwnedArray<Context::DeferredAccess> kept;
    for (uint32_t i = first; i < context.deferred_access.size(); i++)
        kept.append(context.deferred_access[i]);
    context.deferred_access.resize(first);
    of_declared = true;
    for (const Context::DeferredAccess &use : kept)
        (void)accessible(use.at, use.member, use.naming);
}

/* [class.friend]/7: the class template's specialization that defines the
   friend function `f`, or the friend template `f` is a specialization of */
static Optional<Class> defining_instance(Function f)
{
    if (auto made = f.friend_of_instance())
        return made;
    auto of = f.specialization();
    if (!of)
        return none_value;
    auto pattern = of->of().definition().pattern();
    if (!pattern)
        return none_value;
    return pattern->as_function()->friend_of_instance();
}

/* `c` is a specialization of the template whose pattern `pattern` is */
static bool specializes(Class c, Class pattern)
{
    auto made = c.specialization();
    return made && made->of().pattern() == Optional<Declaration>(pattern);
}

AccessRules::Site AccessRules::here() const
{
    if (of_declared) {
        Optional<Function> function;
        if (context.used_by.entity)
            function = context.used_by.entity->as_function();
        return {.scope = context.used_by.region.value_or(context.scope()),
                .instance = none_value,
                .function = function,
                .template_ = context.used_by.entity,
                .deduced = context.used_by.deduced};
    }
    Site site{.scope = context.scope(),
              .instance = none_value,
              .function = context.enclosing_function(),
              .template_ = context.used_by.entity,
              .deduced = context.used_by.deduced};
    /* ([class.friend]/7: a friend a class template's specialization
       defines is in that class's lexical scope) */
    Optional<Class> defined_by;
    if (site.function)
        defined_by = defining_instance(*site.function);
    if (defined_by)
        site.instance = defined_by->members();
    else if (site.function)
        site.instance = site.function->scope();
    else if (auto class_ = context.enclosing_initializer_class())
        site.instance = class_->members();
    return site;
}

/* [temp.friend]/1: a friend template befriends its specializations */
static bool befriends(const Context &context, Class n, Declaration d)
{
    if (n.is_friend(d))
        return true;
    /* ([dcl.link]/6: one function with C language linkage, whichever of its
       declarations is named) */
    if (d.has_c_language_linkage() && d.as_function())
        for (Optional<FriendIndex> f = n.first_friend(); f;)
            if (NameLookup::same_entity(context.next_friend(f), d))
                return true;
    Optional<Specialization> made;
    if (auto c = d.as_class())
        made = c->specialization();
    else if (auto f = d.as_function())
        made = f->specialization();
    return made && n.is_friend(made->of());
}

bool class_in_member_or_friend(Class from, Class n)
{
    for (Optional<Scope> s = from.members(); s; s = s->enclosing()) {
        if (*s == n.members())
            return true;
        auto owner = s->owner();
        if (!owner)
            continue;
        if (n.is_friend(*owner))
            return true;
        auto c = owner->as_class();
        if (!c)
            continue;
        if (auto made = c->specialization(); made && n.is_friend(made->of()))
            return true;
    }
    return false;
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
    if (r.template_ && befriends(context, n, *r.template_))
        return true;
    /* (a constructor's deduction guide has the constructor's access) */
    if (r.template_ && within_member_or_friend(r.template_->scope(), n))
        return true;
    if (r.deduced && specializes(n, *r.deduced))
        return true;
    /* (... of a specialization that is a friend) */
    if (r.deduced && n.befriends_specialization_of(*r.deduced))
        return true;
    /* [impl.clang] a friend declaration clang does not support, of the class
       or its pattern, befriends everything */
    for (DeclarationIndex open : context.open_classes) {
        if (open == n.index())
            return true;
        if (auto made = n.specialization())
            if (auto pattern = made->of().pattern();
                pattern && pattern->index() == open)
                return true;
    }
    /* (an instantiated member's body is analysed in its template's scope,
       but the function is the specialization's) */
    return within_member_or_friend(r.scope, n) ||
           within_member_or_friend(r.instance, n) ||
           (r.function && befriends(context, n, *r.function));
}

bool AccessRules::within_member_or_friend(Optional<Scope> from, Class n) const
{
    Scope region = n.members();
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        if (*s == region)
            return true;
        if (auto owner = s->owner(); owner && befriends(context, n, *owner))
            return true;
        /* (an instantiation's local class is in its template's scope, but
           the function is the specialization's) */
        auto f = local_in(*s);
        if (f && (befriends(context, n, *f) ||
                  within_member_or_friend(f->scope(), n)))
            return true;
        /* ([class.friend]/7: a friend's, of the class that defines it) */
        Optional<Class> defined_by;
        if (f)
            defined_by = defining_instance(*f);
        if (defined_by && within_member_or_friend(defined_by->members(), n))
            return true;
    }
    return false;
}

/* [class.local]/1, [class.access]/2: the function a local class is
   declared in, whose access its members have */
Optional<Function> AccessRules::local_in(Scope s)
{
    auto c = scope_class(s);
    if (!c || s != c->members())
        return none_value;
    return c->scope().function();
}

/* [class.access.base]/1: "If a class is declared to be a base class
   ([class.derived]) for another class using the public access specifier,
   the public members of the base class are accessible as public members
   of the derived class and protected members of the base class are
   accessible as protected members of the derived class." (and so on for
   protected and private: the more restrictive of the two; a private
   member of the base is no member of the derived class's to name) */
bool AccessRules::reaches(Class n, Class owner, MemberAccess least,
                          IndexSet<DeclarationIndex> &met)
{
    if (n == owner)
        return true;
    if (!met.insert(n.index()))
        return false;
    for (BaseClass edge : n.bases())
        if (edge.access <= least && reaches(edge.base, owner, least, met))
            return true;
    return false;
}

Optional<MemberAccess> AccessRules::as_member_of(Class n, Class owner,
                                                 MemberAccess declared)
{
    if (Declaration(n) == Declaration(owner))
        return declared;
    /* (what is private in a direct base is no member of `n` to name) */
    Optional<MemberAccess> best;
    for (MemberAccess inner : {MemberAccess::Public, MemberAccess::Protected}) {
        if (inner < declared || (best && *best <= inner))
            continue;
        for (BaseClass edge : n.bases()) {
            MemberAccess access = std::max(inner, edge.access);
            IndexSet<DeclarationIndex> met;
            if ((!best || access < *best) &&
                reaches(edge.base, owner, inner, met))
                best = access;
        }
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
    if (access == MemberAccess::Public || !context.checks_access() ||
        in_member_or_friend(r, n))
        return true;
    if (access != MemberAccess::Protected)
        return false;
    if (r.template_ && within_derived(r.template_->scope(), n, object))
        return true;
    /* (a deduction guide's, of a class that a dependent base may derive from
       `n`: the class's instantiation checks the constructor) */
    if (r.deduced && r.deduced->dependent_base_count() != 0)
        return true;
    IndexSet<DeclarationIndex> refused;
    return within_derived(r.scope, n, object) ||
           within_derived(r.instance, n, object) ||
           (object && friend_of_derived(r, *object, n, refused));
}

/* [class.protected]/1: "access to a protected member is granted because the
   reference occurs in a friend or member of some class C", "the class of
   the object expression shall be C or a class derived from C": a friend of
   `of` or of a class between it and `n` */
bool AccessRules::friend_of_derived(const Site &r, Class of, Class n,
                                    IndexSet<DeclarationIndex> &refused) const
{
    if (Declaration(of) == Declaration(n) || !refused.insert(of.index()) ||
        !of.derives_from(n))
        return false;
    bool granted = in_member_or_friend(r, of);
    for (BaseClass edge : of.bases())
        granted = granted || friend_of_derived(r, edge.base, n, refused);
    return granted;
}

/* [class.access.base]/4, [class.protected]/1: `from` is in a member of a
   class P derived from `n`, `object` a P */
bool AccessRules::within_derived(Optional<Scope> from, Class n,
                                 Optional<Class> object)
{
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        if (auto f = local_in(*s); f && within_derived(f->scope(), n, object))
            return true;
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
    IndexSet<DeclarationIndex> refused;
    return named_through(r, member, naming, object, refused);
}

bool AccessRules::named_through(const Site &r, Declaration member, Class naming,
                                Optional<Class> object,
                                IndexSet<DeclarationIndex> &refused) const
{
    if (!refused.insert(naming.index()))
        return false;
    auto class_ = member_class(member);
    if (!class_)
        return true;
    Class owner = *class_;
    auto access = as_member_of(naming, owner, member.member_access());
    if (access && granted(r, *access, naming, object))
        return true;
    /* (a non-static member's object is asked on the way too: it is a
       protected member of the class it is named in, [class.protected]/1) */
    for (BaseClass edge : naming.bases())
        if ((edge.base == owner || edge.base.derives_from(owner)) &&
            granted(r, edge.access, naming, object) &&
            named_through(r, member, edge.base, object, refused))
            return true;
    return false;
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
    IndexSet<DeclarationIndex> refused;
    return base_through(r, derived, base, refused);
}

bool AccessRules::base_through(const Site &r, Class derived, Class base,
                               IndexSet<DeclarationIndex> &refused) const
{
    if (!refused.insert(derived.index()))
        return false;
    auto invented = as_member_of(derived, base, MemberAccess::Public);
    if (invented && granted(r, *invented, derived, Optional<Class>()))
        return true;
    for (BaseClass edge : derived.bases())
        if (edge.base.derives_from(base) &&
            granted(r, edge.access, derived, Optional<Class>()) &&
            base_through(r, edge.base, base, refused))
            return true;
    return false;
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

Checked AccessRules::redeclared(SyntaxElement at, Declaration earlier)
{
    /* (`class C *` in a class may declare a namespace's C) */
    Scope here = context.scope().outside_template_parameters();
    if (!context.specified_access || here.kind() != ScopeKind::Class ||
        !(earlier.scope() == here) ||
        earlier.member_access() == *context.specified_access)
        return done;
    Failed failed = context.ill_formed(
        at, "class.access.spec", "'{}' redeclared with '{}' access",
        earlier.name(), spelled(*context.specified_access));
    context.note(earlier.where(), "previously declared '{}' here",
                 spelled(earlier.member_access()));
    return failed;
}

Checked AccessRules::accessible(Location at, Declaration member)
{
    auto owner = member_class(member);
    if (!owner)
        return done;
    return accessible(at, member, *owner);
}

/* the using-declaration of `naming`, or of a class it is derived from, that
   introduces the conversion function `target`; `without`: the classes with
   none, each asked once */
static Optional<Declaration>
conversion_introduced(Context &context, Class naming, Declaration target,
                      IndexSet<DeclarationIndex> &without)
{
    LookupResult own = context.lookup_in(naming.members(), target.name());
    for (auto it = own.begin(); it != own.end(); ++it)
        if (it.entry().is_using() && *it == target)
            return it.entry().introduction();
    for (BaseClass base : naming.bases()) {
        if (!without.insert(base.base.index()))
            continue;
        if (auto found =
                conversion_introduced(context, base.base, target, without))
            return found;
    }
    return none_value;
}

Declaration AccessRules::introduced(Class naming, Declaration member)
{
    auto owner = member_class(member);
    if (member.name().is_constructor() ||
        (owner && Declaration(naming) == Declaration(*owner)))
        return member;
    Declaration target = member;
    if (auto f = member.as_function())
        if (auto made = f->specialization())
            target = made->of();
    /* ([class.member.lookup]/4: a class's conversion functions of other types
       are other names, found in several base classes) */
    if (member.name().is_conversion()) {
        IndexSet<DeclarationIndex> without;
        return conversion_introduced(context, naming, target, without)
            .value_or(member);
    }
    auto looked_up = MemberLookupRules(context).lookup(naming, member.name(),
                                                       member.where());
    if (!looked_up)
        return member;
    LookupResult found = looked_up->found;
    /* (of an enumerator the class has twice, the last declaration's
       access, [impl.clang]) */
    Declaration last = member;
    for (auto it = found.begin(); it != found.end(); ++it)
        if (it.entry().is_using() && *it == target) {
            last = it.entry().introduction();
            if (!member.as_enumerator())
                break;
        }
    return last;
}

/* ([impl.clang]: the access is that of the binding in the first base class
   that has the enumerator, along any path to it when it is public there) */
bool AccessRules::inherited_accessible(Declaration member, Class naming,
                                       IndexSet<DeclarationIndex> &refused)
{
    Declaration binding = introduced(naming, member);
    auto binder = member_class(binding);
    /* (its own: asked already) */
    if (binder && Declaration(*binder) == Declaration(naming))
        return false;
    bool public_ = binding.member_access() == MemberAccess::Public;
    for (BaseClass edge : naming.bases()) {
        if (!refused.insert(edge.base.index()))
            continue;
        auto looked_up = MemberLookupRules(context).lookup(
            edge.base, member.name(), member.where());
        if (!looked_up)
            continue;
        auto first = looked_up->found.first();
        if (!first || *first != member)
            continue;
        if (granted(here(), edge.access, naming, Optional<Class>()) &&
            (named_accessible(here(), introduced(edge.base, member), edge.base,
                              Optional<Class>()) ||
             inherited_accessible(member, edge.base, refused)))
            return true;
        if (!public_)
            return false;
    }
    return false;
}

Checked AccessRules::nameable(Location at, Declaration member, Class naming,
                              Optional<Declaration> introduction)
{
    if (named_accessible(here(), named_by(naming, member, introduction), naming,
                         Optional<Class>()))
        return done;
    return accessible(at, member, naming, introduction);
}

Declaration AccessRules::named_by(Class naming, Declaration member,
                                  Optional<Declaration> introduction)
{
    if (introduction)
        return *introduction;
    return introduced(naming, member);
}

/* [impl.clang]: whether an instantiation of the pattern `f` could be the
   function `befriended`, by their names, scopes and types: the access is
   then the instantiation's to check */
static bool might_instantiate_to(Function f, Function befriended)
{
    if (!(f.name() == befriended.name()) ||
        !(f.scope().outside_template_parameters() == befriended.scope()) ||
        f.parameters().size() != befriended.parameters().size() ||
        !Declaration(f).is_pattern())
        return false;
    bool same = f.return_type().is_dependent() ||
                f.return_type() == befriended.return_type();
    for (auto [mine, theirs] :
         std::views::zip(f.parameters(), befriended.parameters()))
        same = same && (mine.type.is_dependent() || mine.type == theirs.type);
    return same;
}

/* [temp.friend]/1: `n` befriends a specialization of the function template
   `f` is the pattern of */
static bool specialization_befriended(const Context &context, Class n,
                                      Function f)
{
    bool found = false;
    for (Optional<FriendIndex> next = n.first_friend(); next;)
        if (auto function = context.next_friend(next).as_function()) {
            found = found || might_instantiate_to(f, *function);
            if (auto made = function->specialization())
                if (auto pattern = made->of().pattern())
                    found = found || *pattern == Declaration(f);
        }
    return found;
}

Checked AccessRules::check_specialization(Function made, Function pattern)
{
    return check_kept({.scope = made.scope(), .function = made}, pattern);
}

Checked AccessRules::check_specialization(Class made, Class pattern)
{
    return check_kept({.scope = made.members()}, pattern);
}

Checked AccessRules::check_kept(const Site &site, Declaration pattern)
{
    Checked checked = done;
    for (const Context::SpecializationAccess &kept :
         context.specialization_access) {
        const Context::DeferredAccess &use = kept.use;
        if (kept.pattern != pattern.index())
            continue;
        if (use_allowed(site, use))
            continue;
        MemberAccess access = use.member.member_access();
        checked = context.ill_formed(
            use.at, "class.access", "'{}' is a {} member of '{}'",
            use.member.name(), spelled(access), Declaration(use.naming));
        declared_here(use.member, access);
    }
    return checked;
}

/* a use kept, from `site` */
bool AccessRules::use_allowed(const Site &site,
                              const Context::DeferredAccess &use) const
{
    /* [class.protected]/1: of a non-static member through its object */
    Optional<Class> object;
    auto called = use.member.as_function();
    if (use.member.as_data_member() || (called && called->object_class()))
        object = use.naming;
    return named_accessible(site, use.member, use.naming, object);
}

bool AccessRules::requirement_allowed(Expression pattern) const
{
    bool allowed = true;
    for (const Context::RequirementAccess &kept : context.requirement_access)
        if (kept.requirement == pattern.index())
            allowed = allowed && use_allowed(here(), kept.use);
    return allowed;
}

static Optional<Declaration> innermost_class(Scope from)
{
    for (Optional<Scope> s = from; s; s = s->enclosing())
        if (auto c = scope_class(*s))
            return *c;
    return none_value;
}

/* the innermost class around `from`, if it or one it is nested in, whose
   access it has ([class.access.nest]/1), has a dependent base */
static Optional<Declaration> class_of_dependent_base(Optional<Scope> from)
{
    Optional<Declaration> innermost;
    for (Optional<Scope> s = from; s; s = s->enclosing()) {
        auto c = scope_class(*s);
        if (!c)
            continue;
        if (!innermost)
            innermost = *c;
        if (c->is_pattern() && c->dependent_base_count() != 0)
            return innermost;
    }
    return none_value;
}

/* the use at `at` is each specialization's to check, not the template's: a
   requirement's, or those of `pattern` (none: it cannot be left) */
bool AccessRules::left_to_instance(Location at, Declaration member,
                                   Class naming, Optional<Declaration> pattern)
{
    Context::DeferredAccess use{.at = at, .member = member, .naming = naming};
    if (context.requirement_uses) {
        context.requirement_uses->append(use);
        return true;
    }
    if (!pattern)
        return false;
    context.specialization_access.append(
        {.pattern = pattern->index(), .use = use});
    return true;
}

Checked AccessRules::accessible(Location at, Declaration member, Class naming,
                                Optional<Declaration> introduction,
                                Optional<Class> through)
{
    /* [namespace.udecl]/19: an inherited constructor is accessible where
       the base class's own would be; [class.protected]/1: a protected one
       through the object of the class that inherits it */
    if (auto inheriting = member.as_function();
        inheriting && inheriting->inherited_from()) {
        Function original = inheriting->original_constructor();
        return accessible(at, original, *original.object_class(), none_value,
                          inheriting->object_class());
    }
    Declaration declaration = named_by(naming, member, introduction);
    MemberAccess declared = declaration.member_access();
    auto class_ = member_class(declaration);
    /* (a namespace's enumerator, [enum.udecl], hidden by nothing) */
    if (!class_)
        return done;
    Class owner = class_->enclosing_named();
    if (declared == MemberAccess::Public &&
        Declaration(naming) == Declaration(owner))
        return done;
    if (context.access_exempt)
        return done;
    /* [class.protected]/1: of a non-static member through its object */
    Optional<Class> object;
    auto called = member.as_function();
    if (member.as_data_member() || (called && called->object_class()))
        object = through.value_or(naming);
    if (named_accessible(here(), declaration, naming, object))
        return done;
    IndexSet<DeclarationIndex> refused;
    if (member.as_enumerator() && inherited_accessible(member, naming, refused))
        return done;
    if (context.defer_access) {
        context.deferred_access.append(
            {.at = at, .member = member, .naming = naming});
        return done;
    }
    /* [class.friend]: a specialization of the template whose pattern this is
       may be a friend, or the class A<int> that a member of A<T> names: a
       member function's names are checked for each specialization's
       definition, the pattern's others are not */
    auto f = context.enclosing_function();
    /* (an instance is one of them, or is not) */
    bool instance = !context.in_template();
    for (Optional<Scope> s = context.scope(); s && !instance;
         s = s->enclosing())
        if (auto c = scope_class(*s);
            c &&
            (owner.befriends_specialization_of(*c) || specializes(owner, *c))) {
            /* (one in no function is the innermost class's, [temp.inst]/3; one
               before the declarator-id of a member function defined there is
               that function's) */
            Optional<Declaration> pattern;
            if (f && f->member_of() == *c)
                pattern = *f;
            else if (!f && of_declared && here().function)
                pattern = *here().function;
            else if (!f)
                pattern = innermost_class(context.scope());
            if (Declaration(naming).is_pattern() ||
                !left_to_instance(at, member, naming, pattern))
                return context.not_yet(at, "temp.friend",
                                       "an access in a class template that one "
                                       "of its specializations may have");
            return done;
        }
    if (f && specialization_befriended(context, naming, *f) &&
        left_to_instance(at, member, naming, Declaration(*f)))
        return done;
    /* [temp.dep.type]: a dependent base of a class template may derive
       from the member's class: a protected name is asked again of each
       specialization */
    if (declared == MemberAccess::Protected) {
        /* (a member function's declarator: the function is not made yet) */
        Optional<Function> of = f;
        if (!of && of_declared)
            of = here().function;
        Optional<Class> p;
        Optional<Declaration> pattern;
        if (of) {
            p = of->member_of();
            pattern = Declaration(*of);
        } else {
            pattern = innermost_class(context.scope());
            if (pattern)
                p = pattern->as_class();
        }
        if (p && p->dependent_base_count() != 0 &&
            left_to_instance(at, member, naming, pattern))
            return done;
    }
    /* (... named in the class's own declarations, a local class's too) */
    if (declared == MemberAccess::Protected)
        if (auto left = class_of_dependent_base(here().scope);
            left && left_to_instance(at, member, naming, left))
            return done;
    auto access = as_member_of(naming, owner, declared);
    if (access && declared == MemberAccess::Protected &&
        *access == MemberAccess::Protected &&
        Declaration(naming) == Declaration(owner)) {
        /* (accessible from a derived class, but not through this object) */
        for (Optional<Scope> s = here().scope; s; s = s->enclosing()) {
            auto p = scope_class(*s);
            if (!p || !p->derives_from(owner))
                continue;
            Failed failed = context.ill_formed(
                at, "class.protected", "'{}' is a protected member of '{}'",
                declaration.name(), Declaration(owner));
            context.note(declaration.where(),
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
    if (declaration.as_function())
        context.deleted_chosen();
    if (declaration.name().is_constructor())
        reported = context.ill_formed(at, "class.access",
                                      "calling a {} constructor of class '{}'",
                                      spelled(effective), Declaration(owner));
    else
        reported = context.ill_formed(
            at, "class.access", "'{}' is a {} member of '{}'",
            MemberName{declaration}, spelled(effective), Declaration(owner));
    Failed failed = *reported;
    /* (clang's note: the member's own access when it is private in its
       class, else the inheritance that constrains it) */
    if (Declaration(naming) == Declaration(owner) ||
        declared == MemberAccess::Private) {
        declared_here(declaration, declared);
        return failed;
    }
    constrained_here(naming, owner);
    context.note(declaration.where(), "member is declared here");
    return failed;
}

Checked AccessRules::befriended(Location at, Declaration member)
{
    auto owner = member.scope().owner();
    if (!owner || !owner->as_class())
        return done;
    Class of = *owner->as_class();
    if (named_accessible(here(), member, of, Optional<Class>()))
        return done;
    MemberAccess access = member.member_access();
    Failed failed = context.ill_formed(
        at, "class.friend", "friend function '{}' is a {} member of '{}'",
        MemberName{member}, spelled(access), Declaration(of));
    declared_here(member, access);
    return failed;
}

/* [class.pre]/2: "For purposes of access checking, the injected-class-name
   is treated as if it were a public member name." */
Checked AccessRules::injected_accessible(Location at, Class c, Class naming)
{
    if (Declaration(c) == Declaration(naming) ||
        is_base_accessible(here(), naming, c))
        return done;
    MemberAccess effective = MemberAccess::Private;
    if (auto invented = as_member_of(naming, c, MemberAccess::Public))
        effective = *invented;
    Failed failed = context.ill_formed(
        at, "class.access", "'{}' is a {} member of '{}'",
        Declaration(c).name(), spelled(effective), Declaration(c));
    constrained_here(naming, c);
    context.note(Declaration(c).where(), "member is declared here");
    return failed;
}

Checked AccessRules::base_accessible(Location at, Class derived, Class base,
                                     bool downward)
{
    if (is_base_accessible(here(), derived, base))
        return done;
    auto invented = as_member_of(derived, base, MemberAccess::Public);
    MemberAccess effective = MemberAccess::Private;
    if (invented)
        effective = *invented;
    /* (clang's) */
    Failed failed{Failure::Diagnosed};
    if (downward)
        failed = context.ill_formed(
            at, "class.access.base", "cannot cast {} base class '{}' to '{}'",
            spelled(effective), Declaration(base), Declaration(derived));
    else
        failed = context.ill_formed(
            at, "class.access.base",
            "cannot cast '{}' to its {} base class '{}'", Declaration(derived),
            spelled(effective), Declaration(base));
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
    return named_accessible(
        {.scope = of.members(), .instance = none_value, .function = {}}, member,
        owner, object);
}

Checked AccessRules::virtual_bases_accessible(Class c)
{
    HackShare hack_share(26);
    /* ([special]/7: those of an abstract class are not potentially
       constructed; [temp.inst]/4: a template's own definition makes no
       object) */
    if (!c.has_virtual_bases() || c.is_abstract() ||
        c.members().is_templated() || !context.mark_virtual_bases_asked(c))
        return done;
    Site inside{.scope = c.members(), .instance = none_value, .function = {}};
    Checked checked = done;
    for (BaseClass base : c.virtual_bases()) {
        /* ([impl.clang]: not of one whose destructor does nothing) */
        if (!base.base.has_nontrivial_destructor() &&
            !base.base.has_restricted_destructor())
            continue;
        if (is_base_accessible(inside, c, base.base))
            continue;
        MemberAccess effective = MemberAccess::Private;
        if (auto invented = as_member_of(c, base.base, MemberAccess::Public))
            effective = *invented;
        /* (clang's words) */
        checked = context.ill_formed(
            Declaration(c).where(), "class.access.base",
            "inherited virtual base class '{}' has {} destructor",
            Declaration(base.base), spelled(effective));
        constrained_here(c, base.base);
    }
    return checked;
}

template <typename At>
Checked AccessRules::destructor_access(At at, Class c, Destroyed what)
{
    /* (what makes the object marks that: of a call's result, the callee) */
    if (!context.within.unevaluated &&
        (what == Destroyed::Deleted || what == Destroyed::Variable ||
         what == Destroyed::Temporary))
        context.mark_constructed(c, context.location(at), ObjectUse::Destroyed);
    /* [class.dtor]/14: an implicitly-defined destructor calls those of the
       virtual base classes too */
    if (!context.within.unevaluated && !c.destructor())
        if (Checked checked = virtual_bases_accessible(c); !checked)
            return checked;
    if (auto destructor = c.destructor())
        if (Checked usable =
                available(context, context.location(at), *destructor);
            !usable)
            return usable;
    if (!c.has_restricted_destructor())
        return done;
    if (destruction(c).subobject_deleted) {
        Failed failed = context.ill_formed(at, "dcl.fct.def.delete",
                                           "attempt to use a deleted function");
        SpecialMemberRules(context).deleted_destructor_because(c);
        return failed;
    }
    auto destructor = c.destructor();
    /* [class.protected]/1 does not apply to destructors of base class
       subobjects: no object expression names them */
    Optional<Class> object;
    if (what != Destroyed::Base)
        object = c;
    if (auto provided = c.provided_destructor())
        if (Checked used =
                TemplateRules(context).use(*provided, context.location(at));
            !used)
            return used;
    if (!destructor || named_accessible(here(), *destructor, c, object))
        return done;
    MemberAccess access = destructor->member_access();
    const char *spelled_access = spelled(access);
    /* (clang's messages) */
    Failed failed{};
    switch (what) {
    case Destroyed::Variable:
    case Destroyed::Deleted:
        failed = context.ill_formed(at, "class.dtor",
                                    "variable of type '{}' has {} destructor",
                                    Declaration(c), spelled_access);
        break;
    case Destroyed::Temporary:
        failed = context.ill_formed(at, "class.temporary",
                                    "temporary of type '{}' has {} destructor",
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

Checked AccessRules::accessible_found(Location at, const LookupResult &found,
                                      Optional<Class> through)
{
    auto entry = found.first_entry();
    if (!entry || entry->target().as_function())
        return done;
    /* [class.access]/4: of overloaded functions, "the function
       selected by overload resolution" is checked */
    if (auto t = entry->target().as_template();
        t && t->templated() == DeclarationKind::Function &&
        ++found.begin() != found.end())
        return done;
    auto naming = found.naming();
    if (found.is_injected())
        return injected_accessible(at, *entry->target().as_class(), *naming);
    if (naming)
        return accessible(at, entry->target(), *naming, none_value, through);
    return accessible(at, entry->introduction());
}

bool AccessRules::found_allowed(Location at, const LookupResult &found) const
{
    auto entry = found.first_entry();
    auto naming = found.naming();
    return entry && naming &&
           use_allowed(
               here(),
               {.at = at, .member = entry->target(), .naming = *naming});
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

} // namespace cplusplus::sema

} // extern "C++"
