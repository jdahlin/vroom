/*
 * lookup.h: [basic.lookup] what a name lookup finds (doc/PLAN-sema2.md):
 * the declarations of one name in the one scope where the lookup stopped
 * ([basic.lookup]/1: "Name lookup ... terminates as soon as a declaration
 * is found for the name"), in the order of their first declarations.
 * Nothing, one entity, or several: a function's overloads ([over.load]),
 * or, where a declaration may hide another in the same scope, mixed kinds.
 */
#pragma once

#include "scope.h"

namespace cplusplus::sema2
{

class LookupResult
{
  public:
    /* the declarations found, for a range-for: the first, then the
       others of the name in its scope, in declaration order */
    class Iterator
    {
      public:
        Declaration operator*() const;
        Iterator &operator++();
        friend bool operator==(const Iterator &a, const Iterator &b)
        {
            return a.at == b.at && (!a.at || a.home == b.home);
        }

      private:
        friend class LookupResult;
        Iterator(const Storage *home, Optional<DeclarationIndex> at)
            : home(home), at(at)
        {
        }
        const Storage *home;
        Optional<DeclarationIndex> at;
    };
    Iterator begin() const;
    Iterator end() const
    {
        return {{}, none_value};
    }
    [[nodiscard]] bool empty() const
    {
        return !found;
    }
    /* the first declaration found (in declaration order), if any */
    [[nodiscard]] Optional<Declaration> first() const
    {
        return found;
    }
    /* the scope where the lookup stopped, if it found anything */
    [[nodiscard]] Optional<Scope> scope() const;

  private:
    /* (made by the lookup alone, from the first declaration of the name
       in the scope where it stopped, or none) */
    friend class Context;
    explicit LookupResult(Optional<Declaration> found) : found(found)
    {
    }
    Optional<Declaration> found;
};

} // namespace cplusplus::sema2
