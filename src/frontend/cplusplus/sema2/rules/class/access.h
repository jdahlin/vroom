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

namespace cplusplus::sema2
{

class AccessRules
{
  public:
    explicit AccessRules(Context &context) : context(context)
    {
    }
    /* [class.access]/4: "the access to a name is checked": the entry's
       introduction (a using-declaration has its own access,
       [namespace.udecl]/19) named at `at` from the scope of the use */
    Checked accessible(SyntaxElement at, LookupEntry found);
    /* the same of a member found by its own declaration (a member
       function selected by overload resolution, a data member) */
    Checked accessible(SyntaxElement at, Declaration member);
    /* a class region's lookup at `at`: the first declaration found when
       it is no function (functions wait for overload resolution) */
    Checked accessible_found(SyntaxElement at, const LookupResult &found);
    /* [class.dtor]/15: "A program is ill-formed if a destructor that is
       potentially invoked is deleted or not accessible from the context
       of the invocation": of a variable, a member subobject or a base
       class subobject (whose protected destructor a derived class's may
       call, [class.protected]) of class `c`, at `at` */
    enum class Destroyed : uint8_t { Variable, Field, Base };
    Checked destructor_accessible(SyntaxElement at, Class c, Destroyed what);
    Checked destructor_accessible(Location at, Class c, Destroyed what);

  private:
    /* [class.access]/1: `member` may be named here (a member or friend of
       its class; `derived`: or of a class derived from it) */
    bool is_accessible(Declaration member, bool derived);
    template <typename At>
    Checked destructor_access(At at, Class c, Destroyed what);
    void declared_here(Declaration member, MemberAccess access);
    Context &context;
};

} // namespace cplusplus::sema2
