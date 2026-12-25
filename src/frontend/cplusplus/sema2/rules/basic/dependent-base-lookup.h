/*
 * dependent-base-lookup.h: [temp.dep]/3 "the scope of a dependent base class
 * is not examined" by unqualified lookup; [impl.clang] with
 * -fms-compatibility, as MSVC, a name that nothing declares is looked up in
 * it all the same, with a warning: a type of a base's template at once,
 * another name in each instantiation.
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class DependentBaseLookup
{
  public:
    explicit DependentBaseLookup(Context &context) : context(context)
    {
    }
    /* the undeclared name `id`, which the primary template of a dependent
       base (or a partial specialization that is the base) declares as a
       type: the member of the instantiation, warned of */
    Optional<Type> known_type(SyntaxElement id);
    /* ... whether there is one */
    bool names_known_type(Name name);
    /* the undeclared name `id` where only a type can be named or a
       nested-name-specifier starts, in a member function of a class with
       dependent bases */
    Optional<Type> assumed_member(SyntaxElement id);
    /* a call written here whose callee lookup finds no function for, or
       none that takes the arguments, waits for the instantiation */
    bool calls_wait() const;
    /* the undeclared name `id` is a member of the unknown bases of `derived`:
       clang's warning */
    void warn_undeclared(SyntaxElement id, Class derived);
    /* the call at `at` of `name`, which nothing declares, in an
       instantiation of a member of `c`: its members.  Without
       -fms-compatibility they are the reason of an error ("explicit
       qualification required") */
    Analysed<LookupResult> called_member(Class c, Name name, Location at);

  private:
    enum class Found : uint8_t { Nothing, Type, Other };
    Found type_in_bases(Class derived, Name name, uint32_t depth);
    Optional<Class> pattern_of(Type base, Class derived);
    Optional<Class> deriving_from_type(Name name);

    Context &context;
};

} // namespace cplusplus::sema2
