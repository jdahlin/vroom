/*
 * argument-dependent-lookup.h: [basic.lookup.argdep] Argument-dependent
 * name lookup, as one operation (doc/PLAN-sema2.md): the associated
 * namespaces of a call's argument types, the suppression of /3, and the
 * functions found in them.  The call's analysis takes the declarations;
 * the inline namespace closure of /2 is NameLookup's.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class ArgumentDependentLookup
{
  public:
    /* the lookup of `name` for a call with `arguments`, after unqualified
       lookup found `unqualified` (X; [basic.lookup.argdep]/3); none when
       not `performed` (/1: a qualified or parenthesized name) */
    ArgumentDependentLookup(Context &context, Name name,
                            LookupResult unqualified,
                            const ScratchFrame<Expression> &arguments,
                            bool performed = true);
    ~ArgumentDependentLookup()
    {
        context.associated_types.truncate(known_types);
    }
    ArgumentDependentLookup(const ArgumentDependentLookup &) = delete;
    ArgumentDependentLookup &
    operator=(const ArgumentDependentLookup &) = delete;
    /* the next function or function template of Y that X does not hold
       (each once: a function is a member of one namespace, and each
       namespace is in the set once); none after the last */
    Optional<Declaration> next();

  private:
    /* [basic.lookup.argdep]/2: the namespaces associated with `type` */
    void associate(Type type);
    bool associated(Scope region) const;
    /* /2.2: a class, its direct and indirect base classes (each by its
       class scope among the namespaces: its hidden friends are searched,
       /4.3) and the class of which it is a member */
    /* (`base`: as a base class of one, whose own class is not associated) */
    void associate_class(Class c, bool base = false);
    void associate_arguments(Specialization list);
    /* the class `c`, alone, an associated entity; whether it was one */
    bool associate_members(Class c);
    void associate_namespace_of(Declaration entity, bool base = false);
    /* X, or a searched namespace before the current one, has `d` too: as
       its own member, or `redeclared` */
    bool found_before(Declaration d) const;
    void note_redeclared(LookupEntry entry);
    /* an associated class's friend yielded already is `d`: one function,
       befriended by several of them ([basic.lookup.argdep]/4.3) */
    bool befriended_before(Declaration d) const;

    Context &context;
    Name name;
    LookupResult unqualified;
    ScratchFrame<Scope> namespaces;
    /* the function types and specializations whose entities are in it, from
       here on in context.associated_types: one names another twice, to any
       depth */
    uint32_t known_types;
    /* whether `type` is one of them already (and is from now on) */
    bool known(Type type);
    /* the namespace searched now (one past it), and where in it */
    uint32_t searched = 0;
    LookupResult::Iterator at;
    /* a declaration met so far is a using-declaration or of C language
       linkage: one function may be found in two scopes.  Else a function is
       found in its own scope alone, and none is compared with the others
       (a call is linear in its candidates) */
    bool redeclared = false;
    /* the latest declaration met in the namespace searched now, and whether
       the current one was declared after it.  A friend that its namespace
       declares later ([namespace.memdef]/3) was not: X may lack it */
    Optional<DeclarationIndex> latest;
    bool in_order = true;
    /* of an associated class searched now, the next friend to look at */
    Optional<Class> befriending;
    Optional<FriendIndex> friend_at;
};

} // namespace cplusplus::sema2
