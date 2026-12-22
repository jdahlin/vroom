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
#include "iterator.h"

namespace cplusplus::sema2
{

/* one declaration a lookup found, as it was found: the declaration that
   introduced the name in the scope searched (a using-declaration, or the
   entity's own) and the entity it stands for */
class LookupEntry
{
    template <typename T> friend class cplusplus::Optional;
    LookupEntry() = default;

  public:
    explicit LookupEntry(Declaration introduction)
        : home(introduction.home), at(introduction.index())
    {
    }
    Declaration introduction() const
    {
        return {*home, at};
    }
    Declaration target() const;
    /* [namespace.udecl]/1, [enum.udecl]/2: a using-declaration's */
    bool is_using() const
    {
        return introduction().kind() == DeclarationKind::Using;
    }
    /* the scope it was found in (the introduction's, not the target's) */
    Scope scope() const
    {
        return introduction().scope();
    }

  private:
    const Storage *home{};
    DeclarationIndex at;
};

class LookupResult
{
  public:
    /* the declarations found, for a range-for: the first, then the
       others of the name in its scope, in declaration order */
    class Iterator : public ForwardIterator<Iterator, Declaration>
    {
      public:
        Iterator() = default;
        /* the entity found (an introduction's target) */
        Declaration operator*() const;
        LookupEntry entry() const;
        Iterator &operator++();
        friend bool operator==(const Iterator &a, const Iterator &b)
        {
            return a.at == b.at && (!a.at || a.home == b.home);
        }

      private:
        friend class LookupResult;
        Iterator(const Storage *home, Optional<DeclarationIndex> at,
                 Optional<DeclarationIndex> bound)
            : home(home), at(at), bound(bound)
        {
        }
        const Storage *home{};
        Optional<DeclarationIndex> at;
        Optional<DeclarationIndex> bound;
    };
    /* nothing found */
    LookupResult() : found(none_value)
    {
    }
    Iterator begin() const;
    Iterator end() const
    {
        return {{}, none_value, none_value};
    }
    [[nodiscard]] bool empty() const
    {
        return !found;
    }
    /* the first entity found (in declaration order), if any */
    [[nodiscard]] Optional<Declaration> first() const;
    /* whether some are non-static member functions, or templates of them
       ([over.call.func]/3: called through (*this)) */
    [[nodiscard]] bool has_non_static_member_function() const;
    /* the first as it was found */
    [[nodiscard]] Optional<LookupEntry> first_entry() const
    {
        if (!found)
            return none_value;
        return LookupEntry(*found);
    }
    /* the scope where the lookup stopped, if it found anything */
    [[nodiscard]] Optional<Scope> scope() const;
    /* [temp.dep.candidate]: of these, the declarations made before
       `limit` (the lookup as it was at a template's definition) */
    [[nodiscard]] LookupResult declared_before(DeclarationIndex limit) const;
    /* [class.pre]/2: "The class-name is also inserted into the scope of
       the class itself; this is known as the injected-class-name.": the one
       of `class_`, a member of its own alone */
    static LookupResult injected_class_name(Declaration class_)
    {
        LookupResult made(class_);
        made.bound = class_.index();
        made.injected = true;
        return made;
    }
    [[nodiscard]] bool is_injected() const
    {
        return injected;
    }
    /* [class.access.base]/5: the naming class, "in which the member name
       was looked up and found" (of a lookup in a class) */
    [[nodiscard]] Optional<Declaration> named_in() const
    {
        return naming;
    }
    void name_in(Declaration class_)
    {
        naming = class_;
    }
    /* [temp.local]/4: "A lookup that finds an injected-class-name can
       result in an ambiguity in certain cases (for example, if it is found
       in more than one base class).  If all of the injected-class-names
       that are found refer to specializations of the same class template,
       and if the name is used as a template-name, the reference refers to
       the class template itself and not a specialization thereof, and is
       not ambiguous." */
    [[nodiscard]] Optional<Declaration> other_injected() const
    {
        return other;
    }
    void also_injected(Declaration class_)
    {
        other = class_;
    }

  private:
    /* (made by the lookup alone, from the first declaration that
       introduces the name in the scope where it stopped, or none) */
    friend class Context;
    explicit LookupResult(Optional<Declaration> found) : found(found)
    {
    }
    LookupResult(Declaration found, DeclarationIndex bound)
        : found(found), bound(bound)
    {
    }
    Optional<Declaration> found;
    Optional<Declaration> naming;
    Optional<Declaration> other;
    bool injected = false;
    Optional<DeclarationIndex> bound;
};

} // namespace cplusplus::sema2
