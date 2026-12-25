/*
 * anonymous-unions.h: [class.union.anon] anonymous unions (and structs), and
 * what the members of a union may be.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class AnonymousUnionRules
{
  public:
    explicit AnonymousUnionRules(Context &context) : context(context)
    {
    }
    /* [class.union.anon]/1: the names of the members of the anonymous union
       (`what`: or struct) `c`, declared in the current scope */
    Checked bind_anonymous(Class c, const char *what);
    /* [class.access]: the access of those names, the anonymous union's */
    void names_accessed(Class c, MemberAccess access, bool written);
    /* [class.union]/1: the member `name` of `of` is of no reference type when
       that is a union */
    Checked no_reference_in_union(Class of, Location at, Name name, Type type);
    /* [class.union.anon] (rules/class/anonymous-unions.cpp): the unnamed
       object of `type`, the class of the class-specifier
       `specifiers.anonymous`: a member of the class being defined, or a
       variable of the namespace or block */
    Checked anonymous_object(Type type, const DeclSpecifiers &specifiers);

  private:
    Checked anonymous_variable(Class c, Type type,
                               const DeclSpecifiers &specifiers);
    Context &context;
};

} // namespace cplusplus::sema2
