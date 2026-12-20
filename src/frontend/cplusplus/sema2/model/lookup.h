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
    /* the declarations found, for a range-for */
    class Iterator
    {
      public:
        Declaration operator*() const
        {
            return *at;
        }
        Iterator &operator++()
        {
            ++at;
            skip();
            return *this;
        }
        friend bool operator==(const Iterator &a, const Iterator &b)
        {
            return a.at == b.at;
        }

      private:
        friend class LookupResult;
        Iterator(Scope::Members at, Scope::Members end, Name name)
            : at(at), end(end), name(name)
        {
            skip();
        }
        /* to the next member of the name, or the end */
        void skip()
        {
            while (!(at == end) && !((*at).name() == name))
                ++at;
        }
        Scope::Members at, end;
        Name name;
    };
    Iterator begin() const;
    Iterator end() const;
    [[nodiscard]] bool empty() const
    {
        return !region;
    }
    /* the first declaration found (in declaration order), if any */
    [[nodiscard]] Optional<Declaration> first() const;
    /* the scope where the lookup stopped, if it found anything */
    [[nodiscard]] Optional<Scope> scope() const
    {
        return region;
    }

  private:
    /* (made by the lookup alone: `region` has a declaration of `name`, or
       is none) */
    friend class Context;
    LookupResult(Optional<Scope> region, Name name) : region(region), name(name)
    {
    }
    Optional<Scope> region;
    Name name;
};

} // namespace cplusplus::sema2
