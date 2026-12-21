/*
 * name-lookup.h: [basic.lookup.unqual] Unqualified name lookup and the
 * inline namespace set of [namespace.def]/7, which qualified lookup
 * ([namespace.qual]/2) searches too (doc/PLAN-sema2.md).  The storage's
 * own searches of one scope are Context's (lookup_in, declarations_here);
 * the rule over them, which may report what is not analysed yet, is here.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class NameLookup
{
  public:
    explicit NameLookup(Context &context) : context(context)
    {
    }
    /* [basic.lookup.unqual]/1: the declarations of this name in the
       current scope or, outward, the first scope enclosing it that has
       one, a function's overloads among them ([over.load]) */
    Analysed<LookupResult> unqualified(Name name, Location at);
    Analysed<LookupResult> unqualified(Name name, SyntaxElement at)
    {
        return unqualified(name, context.location(at));
    }
    /* [namespace.def]/7: the declarations of this name in `region` and its
       inline namespace set; in more than one of them: not yet, at `at` */
    Analysed<LookupResult> in_scope(Scope region, Name name, Location at);
    Analysed<LookupResult> in_scope(Scope region, Name name, SyntaxElement at)
    {
        return in_scope(region, name, context.location(at));
    }
    /* [basic.lookup.argdep]/2: the namespace `region` added to the
       associated namespaces `set`, with the inline namespaces around and
       in it, transitively (each one added is an associated namespace the
       rule applies to in turn) */
    static void associated_namespace(Scope region, ScratchFrame<Scope> &set);

  private:
    /* the declaration of `name` in `region`'s inline namespace set, into
       `found` */
    Checked inline_namespace_set(Scope region, Name name, Location at,
                                 Optional<Declaration> &found);
    Context &context;
};

} // namespace cplusplus::sema2
