/*
 * enumeration.h: [dcl.enum] the semantic model's enumerations and their
 * enumerators (doc/PLAN-sema2.md).
 */
#pragma once

#include "constant-value.h"
#include "declaration.h"
#include "scope.h"
#include "type.h"
#include "iterator.h"
#include "instantiation.h"

namespace cplusplus::sema2
{

class Enumerator;

/* [dcl.enum]/2: an enumeration, unscoped (enum) or scoped (enum class,
   enum struct) */
class Enumeration : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Enumeration)
    Enumeration(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    /* [dcl.enum]/2: declared with enum class or enum struct */
    bool is_scoped() const;
    /* [temp.inst]/3: of a class template specialization's scoped member
       enumeration, its enumerator-list's */
    Instantiation instantiation() const;
    /* [dcl.enum]/5: its underlying type was fixed by an enum-base (or, of
       a scoped one, is int) */
    bool has_fixed_underlying_type() const;
    /* [dcl.enum]/5: its underlying type, known once it is fixed or the
       enumeration is complete (None before) */
    FundamentalType underlying_type() const;
    /* [dcl.enum]/8: of one whose underlying type is not fixed, "the values
       representable by a hypothetical integer type with minimal width M
       such that all enumerators can be represented": M, and whether that
       type is signed */
    unsigned value_bits() const;
    /* [temp.dep.type]/9.2: of a template's definition, its underlying type
       depends on a value known in an instantiation alone */
    bool is_dependent() const;
    /* ... of a dependent enum-base, the type written */
    Optional<Type> dependent_base() const;
    Location base_where() const;
    /* [dcl.enum]/3: the underlying type of its `i`th redeclaration, which an
       instantiation compares (none: no more) */
    struct RedeclaredBase {
        Type type;
        Location where;
        bool defines = false;
    };
    Optional<RedeclaredBase> redeclared_base(uint32_t i) const;
    bool has_signed_values() const;
    /* [conv.prom]/3, /4: the type a prvalue of it promotes to */
    FundamentalType promotion_type() const;
    /* [basic.scope.enum]: the region of its enumerators (of a scoped
       one: where they are declared) */
    Scope members() const;
    /* [dcl.enum]/2: its enumerators, in order */
    class Enumerators;
    Enumerators enumerators() const;
    /* [dcl.enum]/1: the enumerator of `name`, if it has one */
    Optional<Enumerator> enumerator(Name name) const;
};

/* [dcl.enum]/2: an enumerator, a named constant */
class Enumerator : public Declaration
{
    SEMA2_HANDLE_OPTIONAL(Enumerator)
    Enumerator(const Storage &storage, DeclarationIndex record)
        : Declaration(storage, record)
    {
    }
    Enumeration enumeration() const;
    /* [dcl.enum]/5: its type: the enumeration's once that is complete,
       before the closing brace its value's (of a fixed underlying type,
       that type) */
    Type type() const;
    /* [dcl.enum]/2: its value, in its type's representation */
    ConstantValue value() const;
    /* in a template's definition: the value it was given, if one, and
       whether its value depends on the template's arguments */
    Optional<Expression> initializer() const;
    bool is_dependent() const;
};

/* an enumeration's enumerators: consecutive declarations, each the next
   in its scope's list */
class Enumeration::Enumerators
{
  public:
    class Iterator : public ForwardIterator<Iterator, Enumerator>
    {
      public:
        Iterator() = default;
        Enumerator operator*() const;
        Iterator &operator++();
        friend bool operator==(Iterator a, Iterator b)
        {
            return a.left == b.left;
        }

      private:
        friend class Enumeration::Enumerators;
        Iterator(const Storage *storage, Optional<DeclarationIndex> at,
                 uint32_t left)
            : storage(storage), at(at), left(left)
        {
        }
        const Storage *storage{};
        Optional<DeclarationIndex> at;
        uint32_t left = 0;
    };
    Iterator begin() const
    {
        return {storage, first, count};
    }
    Iterator end() const
    {
        return {storage, none_value, 0};
    }

  private:
    friend class Enumeration;
    Enumerators(const Storage *storage, Optional<DeclarationIndex> first,
                uint32_t count)
        : storage(storage), first(first), count(count)
    {
    }
    const Storage *storage;
    Optional<DeclarationIndex> first;
    uint32_t count;
};

} // namespace cplusplus::sema2
