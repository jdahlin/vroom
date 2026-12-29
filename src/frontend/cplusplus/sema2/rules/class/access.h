/*
 * access.h: [class.access] Member access control (doc/PLAN-sema2.md), one
 * rule for every use of a member's name: an expression's (E1.E2, a
 * qualified-id), a type's, a nested-name-specifier's, an enumerator's
 * brought in by a using-enum-declaration.  A lookup says what it found and
 * how (LookupEntry); the rule says whether the use may name it.  Overload
 * resolution considers inaccessible candidates, and its caller checks the
 * one selected ([class.access]/4).
 */
#pragma once

#include "../../context/context.h"
#include "../../model/index-set.h"

namespace cplusplus::sema2
{

/* [class.access]/6: "All access controls ... affect the ability to access
   a class member name from the declaration of a particular entity, including
   parts of the declaration preceding the name of the entity being
   declared": while a declaration's decl-specifiers and declarator are read,
   up to `collected`, the uses of inaccessible names are kept, and checked at
   its end as those of the entity that `Context::used_by` says it declares */
class DeferredAccessCheck
{
  public:
    explicit DeferredAccessCheck(Context &context);
    DeferredAccessCheck(const DeferredAccessCheck &) = delete;
    DeferredAccessCheck &operator=(const DeferredAccessCheck &) = delete;
    ~DeferredAccessCheck();
    void collected();
    /* ... not checked at all ([temp.spec]/6): a template-head's before it
       are */
    void waived();
    /* no use was deferred */
    bool empty() const;

  private:
    Context &context;
    Restore<Context::UsedBy> used_by;
    Restore<bool> deferring;
    /* the first kept, with the template-head's; the first of its own */
    uint32_t first;
    uint32_t own;
};

/* a class's members and an instantiation made while a declaration's names
   are deferred have their own context: their names are checked where they
   are */
class ImmediateAccess
{
  public:
    explicit ImmediateAccess(Context &context)
        : deferring(context.defer_access, false)
    {
    }

  private:
    Restore<bool> deferring;
};

/* [class.friend]/2, [temp.friend]/1, [class.access.nest]/1: the members of
   `from` may use the private members of `n`: it is `n`, a friend class of it
   or a specialization of a friend template, or a class nested in one */
bool class_in_member_or_friend(Class from, Class n);

class AccessRules
{
  public:
    explicit AccessRules(Context &context) : context(context)
    {
    }
    /* the uses `DeferredAccessCheck` kept from `first` on, checked as the
       declared entity's */
    void check_deferred(uint32_t first);
    /* `made`, being instantiated from `pattern`: the uses only some of the
       template's specializations are allowed */
    Checked check_specialization(Function made, Function pattern);
    Checked check_specialization(Class made, Class pattern);
    /* ... that the requirement `pattern`, analysed in a template, uses,
       where it is substituted */
    bool requirement_allowed(Expression pattern) const;
    /* [class.access]/4: "the access to a name is checked": the entry's
       introduction (a using-declaration has its own access,
       [namespace.udecl]/19) named at `at` from the scope of the use, in
       its own class */
    Checked accessible(SyntaxElement at, LookupEntry found);
    /* the same of a member found by its own declaration (a member
       function selected by overload resolution), named in its own class */
    Checked accessible(SyntaxElement at, Declaration member)
    {
        return accessible(context.location(at), member);
    }
    Checked accessible(Location at, Declaration member);
    /* [class.access.base]/5: `member` named in class `naming` (an object
       expression's class, or the class whose scope an unqualified name was
       found from), which may reach it through bases; [class.protected]/1:
       a protected non-static member through an object of `through`, where
       it is not of `naming` itself (a qualified name's implicit object) */
    Checked accessible(Location at, Declaration member, Class naming,
                       Optional<Declaration> introduction = none_value,
                       Optional<Class> through = none_value);
    Checked accessible(SyntaxElement at, Declaration member, Class naming)
    {
        return accessible(context.location(at), member, naming);
    }
    /* [class.friend]/9: "A name nominated by a friend declaration shall be
       accessible in the scope of the class containing the friend
       declaration" */
    Checked befriended(Location at, Declaration member);
    /* class `c` by its injected-class-name, found in `naming` */
    Checked injected_accessible(Location at, Class c, Class naming);
    /* the same of a using-declarator, which names no object
       ([class.protected]/1 is not asked) */
    Checked nameable(Location at, Declaration member, Class naming,
                     Optional<Declaration> introduction = none_value);
    /* a class region's lookup at `at`: the first declaration found when
       it is no function (functions wait for overload resolution) */
    Checked accessible_found(Location at, const LookupResult &found,
                             Optional<Class> through = none_value);
    Checked accessible_found(SyntaxElement at, const LookupResult &found)
    {
        return accessible_found(context.location(at), found);
    }
    /* whether it is, asked without a word: nothing is reported or deferred */
    bool found_allowed(Location at, const LookupResult &found) const;
    /* the same where the name is used as a type's or a class's: an
       injected-class-name of several bases is ambiguous ([temp.local]/4) */
    Checked injected_unambiguous(SyntaxElement at, const LookupResult &found);
    /* [class.access.base]/4, /5: "If a base class is accessible, one can
       implicitly convert a pointer to a derived class to a pointer to that
       base class": the conversion at `at` from `derived` to `base`, with
       clang's error when it is not */
    Checked base_accessible(Location at, Class derived, Class base,
                            bool downward = false);
    /* [class.dtor]/15: "A program is ill-formed if a destructor that is
       potentially invoked is deleted or not accessible from the context
       of the invocation": of a variable, a member subobject or a base
       class subobject (whose protected destructor a derived class's may
       call, [class.protected]) of class `c`, at `at` */
    enum class Destroyed : uint8_t {
        Variable,
        Temporary,
        Field,
        Base,
        Deleted, /* by a delete-expression */
    };
    Checked destructor_accessible(SyntaxElement at, Class c, Destroyed what);
    Checked destructor_accessible(Location at, Class c, Destroyed what);
    /* CWG7: a destructor of `c` names the virtual base classes, those its
       bases inherit too, as base classes of `c`: each is an accessible one
       ([class.access.base]/4).  Asked once of a class */
    Checked virtual_bases_accessible(Class c);
    /* [class.default.ctor]/2.8, [class.base.init]/9: a subobject's special
       member `member` (of the subobject's class) usable by the implicit or
       a written constructor of `of`: from a member of `of`, a base's
       protected one too */
    bool subobject_member_usable(Class of, Declaration member, bool base);

    /* [class.access.spec]/4: "When a member is redeclared within its class
       definition, the access specified at its redeclaration shall be the
       same as at its initial declaration." */
    Checked redeclared(SyntaxElement at, Declaration earlier);

  private:
    bool of_declared = false;
    /* [namespace.udecl]/19: `member`, found by its name in `naming`, or the
       using-declaration of a class on the way that introduced it, whose
       access counts */
    Declaration introduced(Class naming, Declaration member);
    /* `introduction` when member lookup already found it */
    Declaration named_by(Class naming, Declaration member,
                         Optional<Declaration> introduction);
    /* where the name is used: the scopes it is in, and the function
       whose body it is in (a friend of a class, [class.friend]/1) */
    struct Site {
        Optional<Scope> scope;
        /* (an instantiation is analysed in its template's scope: that of
           the member made) */
        Optional<Scope> instance;
        Optional<Function> function;
        Optional<Declaration> template_ = none_value;
        Optional<Class> deduced = none_value;
    };
    bool use_allowed(const Site &site,
                     const Context::DeferredAccess &use) const;
    bool left_to_instance(Location at, Declaration member, Class naming,
                          Optional<Declaration> pattern);
    Checked check_kept(const Site &site, Declaration pattern);
    Site here() const;
    /* [class.access.base]/1: the access of `declared`, a member of
       `owner`, as a member of `n` (the most permissive path; none when
       every path passes a private member of a base) */
    static Optional<MemberAccess> as_member_of(Class n, Class owner,
                                               MemberAccess declared);
    /* `owner` is a base of `n` (or `n` itself) by a path of bases none of
       which is less accessible than `least`; `met`: the classes that are
       known to have none */
    static bool reaches(Class n, Class owner, MemberAccess least,
                        IndexSet<DeclarationIndex> &met);
    /* R occurs in a member or friend of class `n`
       ([class.access.base]/4) */
    bool in_member_or_friend(const Site &r, Class n) const;
    bool within_member_or_friend(Optional<Scope> from, Class n) const;
    static Optional<Function> local_in(Scope s);
    static bool within_derived(Optional<Scope> from, Class n,
                               Optional<Class> object);
    bool friend_of_derived(const Site &r, Class of, Class n,
                           IndexSet<DeclarationIndex> &refused) const;
    /* [class.access]/1: `access` as a member of `n` permits a use at `r`;
       a protected one from a class P derived from `n` (when `object`: an
       object of P or of a class derived from it, [class.protected]/1) */
    bool granted(const Site &r, MemberAccess access, Class n,
                 Optional<Class> object) const;
    /* [class.access.base]/5.4: `member`, an enumerator a base of `naming`
       declares for itself, accessible through a base; `refused`: the bases
       it is not accessible through, each asked once */
    bool inherited_accessible(Declaration member, Class naming,
                              IndexSet<DeclarationIndex> &refused);

    /* [class.access.base]/5: `member` named in `naming` is accessible */
    bool named_accessible(const Site &r, Declaration member, Class naming,
                          Optional<Class> object) const;
    /* [class.access.base]/4: `base` is an accessible base of `derived` */
    bool is_base_accessible(const Site &r, Class derived, Class base) const;
    /* (`refused`: the classes known not to do) */
    bool named_through(const Site &r, Declaration member, Class naming,
                       Optional<Class> object,
                       IndexSet<DeclarationIndex> &refused) const;
    bool base_through(const Site &r, Class derived, Class base,
                      IndexSet<DeclarationIndex> &refused) const;
    template <typename At>
    Checked destructor_access(At at, Class c, Destroyed what);
    void declared_here(Declaration member, MemberAccess access);
    /* the note on the base-specifier that makes `member`, or `base`, less
       accessible as a member of `naming` (clang's) */
    void constrained_here(Class naming, Class owner);
    Context &context;
};

} // namespace cplusplus::sema2
