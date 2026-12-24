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
    inline Declaration target() const;
    /* [namespace.udecl]/1, [enum.udecl]/2: a using-declaration's */
    bool is_using() const
    {
        return introduction().kind() == DeclarationKind::Using &&
               !is_block_declaration();
    }
    /* the using-declaration that brought it where it was found, if one did
       ([over.match.funcs]/4, [class.access.base]/5) */
    Optional<Declaration> using_introduction() const
    {
        if (is_using())
            return introduction();
        return none_value;
    }
    /* [basic.link]/6: a block-scope declaration of a function or extern
       variable, whose entity is a member of the enclosing namespace */
    bool is_block_declaration() const;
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
        inline Declaration operator*() const;
        LookupEntry entry() const;
        Iterator &operator++();
        friend bool operator==(const Iterator &a, const Iterator &b)
        {
            return a.at == b.at && (!a.at || a.home == b.home);
        }

      private:
        friend class LookupResult;
        Iterator(const Storage *home, Optional<DeclarationIndex> at,
                 Optional<DeclarationIndex> bound,
                 Run<DeclarationIndex> rest = {}, bool listed = false)
            : home(home), at(at), bound(bound), rest(rest), listed(listed)
        {
        }
        const Storage *home{};
        Optional<DeclarationIndex> at;
        Optional<DeclarationIndex> bound;
        /* (of declarations of several namespaces: those after `at`) */
        Run<DeclarationIndex> rest;
        bool listed = false;
    };
    /* nothing found */
    LookupResult() : found(none_value)
    {
    }
    inline Iterator begin() const;
    Iterator end() const
    {
        return {{}, none_value, none_value};
    }
    [[nodiscard]] bool empty() const
    {
        return !found;
    }
    /* the first entity found (in declaration order), if any */
    [[nodiscard]] inline Optional<Declaration> first() const;
    /* whether some are non-static member functions, or templates of them
       ([over.call.func]/3: called through (*this)) */
    [[nodiscard]] bool has_non_static_member_function() const;
    /* whether each is a function or a function template (or another
       template) */
    [[nodiscard]] bool all_functions() const;
    /* the function found, when it is all that is: no template nor made
       again by an instantiation, and called for no object */
    [[nodiscard]] Optional<Function> only_function() const;
    /* the first as it was found */
    [[nodiscard]] Optional<LookupEntry> first_entry() const
    {
        if (!found)
            return none_value;
        return LookupEntry(*found);
    }
    /* [temp.dep.type]/6: among them a using-declaration of a dependent base
       class: what the name denotes is known in each specialization */
    [[nodiscard]] Optional<BaseUsing> base_using() const;
    /* the scope where the lookup stopped, if it found anything */
    [[nodiscard]] Optional<Scope> scope() const;
    /* [basic.lookup.unqual]: the declarations are of several scopes that a
       using-directive or an inline namespace joins */
    [[nodiscard]] bool of_several_scopes() const
    {
        return several;
    }
    /* `d`, a visible member of its scope of this name that was declared
       after those before it in the scope, is among those found */
    [[nodiscard]] bool declares(Declaration d) const
    {
        return found && !several && d.scope() == found->scope() &&
               (!bound || d.index().precedes(*bound));
    }
    /* [temp.dep.candidate]: of these, the declarations made before
       `limit` (the lookup as it was at a template's definition) */
    [[nodiscard]] LookupResult declared_before(DeclarationIndex limit) const;
    /* [class.pre]/2: `c` by its injected-class-name, a public member of
       itself */
    static LookupResult injected_class_name(Class c);
    /* [class.member.lookup]/4: the conversion function `f`, of the type a
       conversion-function-id names */
    static LookupResult conversion_function(Declaration f);
    [[nodiscard]] bool is_injected() const
    {
        return injected;
    }
    /* [class.access.base]/5: "This naming class is the class in which the
       member name was looked up and found." */
    [[nodiscard]] inline Optional<Class> naming() const;
    void named_in(Class c);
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
    /* [namespace.udir]/6, [namespace.qual]/2: declarations found in more
       than one namespace, listed: the first, then `others` */
    LookupResult(Declaration first, Run<DeclarationIndex> others)
        : found(first), others(others), several(true)
    {
    }
    LookupResult(Declaration found, DeclarationIndex bound)
        : found(found), bound(bound)
    {
    }
    Optional<Declaration> found;
    Run<DeclarationIndex> others;
    bool several = false;
    Optional<DeclarationIndex> bound;
    Optional<Declaration> naming_;
    Optional<Declaration> other;
    bool injected = false;
};

} // namespace cplusplus::sema2
