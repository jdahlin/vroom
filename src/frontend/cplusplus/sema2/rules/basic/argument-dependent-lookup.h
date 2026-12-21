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

    Context &context;
    Name name;
    LookupResult unqualified;
    ScratchFrame<Scope> namespaces;
    /* the namespace searched now (one past it), and where in it */
    uint32_t searched = 0;
    LookupResult::Iterator at;
};

} // namespace cplusplus::sema2
