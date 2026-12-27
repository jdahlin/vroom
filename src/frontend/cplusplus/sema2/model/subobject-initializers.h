/*
 * subobject-initializers.h: which subobject of a class is initialized from
 * what, by an aggregate's elements ([dcl.init.aggr]) and by a constructor's
 * members ([class.base.init]): what constant evaluation and lowering both
 * walk.
 */
#pragma once

#include <utility>
#include "class.h"
#include "expression.h"
#include "function.h"

namespace cplusplus::sema2
{

struct AggregateElement {
    Expression initializer;
    /* the direct base class, or the member */
    Declaration declaration;
    Optional<DataMember> member;
    uint64_t offset = 0;

    /* the member's default member initializer, whose `this` is the
       aggregate's ([class.mem]/9) */
    bool by_default() const
    {
        if (!member)
            return false;
        /* (made again for its place, it is where it was written) */
        auto written = member->default_initializer();
        return written && written->where() == initializer.where();
    }
    /* [impl.clang] (and GCC): in the list a constructor initializes a member
       from, what it lacks: the temporaries of a default member initializer
       that is no T{...} live until the constructor is left */
    bool keeps_temporaries() const
    {
        return by_default() && !initializer.is_written_object();
    }
};

/* [dcl.init.aggr]/2: the direct bases, then the members that are not
   unnamed bit-fields, as long as there are initializers; of a union the one
   member initialized (the one `aggregate` names, else the first) */
class AggregateElements
{
  public:
    AggregateElements(Class c, Expression aggregate)
        : c(c), aggregate(aggregate), base(c.bases().begin()),
          member(c.members().begin())
    {
    }

    Optional<AggregateElement> next()
    {
        if (given == aggregate.argument_count())
            return none_value;
        if (base != c.bases().end()) {
            BaseClass found = *base;
            ++base;
            return AggregateElement{.initializer = aggregate.argument(given++),
                                    .declaration = Declaration(found.base),
                                    .member = none_value,
                                    .offset = found.offset};
        }
        bool union_ = c.key() == ClassKey::Union;
        while (member != c.members().end()) {
            Declaration d = *member;
            ++member;
            auto data = d.as_data_member();
            if (!data || (data->bit_width() && data->name() == Name(0)))
                continue;
            if (union_) {
                if (aggregate.declaration() && !(*aggregate.declaration() == d))
                    continue;
                member = c.members().end();
            }
            return AggregateElement{.initializer = aggregate.argument(given++),
                                    .declaration = d,
                                    .member = data,
                                    .offset = data->offset()};
        }
        return none_value;
    }

  private:
    Class c;
    Expression aggregate;
    decltype(std::declval<const Class &>().bases().begin()) base;
    decltype(std::declval<const Class &>().members().begin()) member;
    uint32_t given = 0;
};

struct ConstructedMember {
    DataMember member;
    /* a mem-initializer, else the default member initializer; none:
       default-initialized */
    Optional<Expression> initializer;
    /* the class of an anonymous union or struct no mem-initializer names:
       its members are walked in the member's place */
    Optional<Class> anonymous;
    /* the initializer is the default member initializer, whose `this` is of
       `c` ([expr.prim.this]/3) */
    bool by_default = false;
    /* the default member initializer it takes is not instantiated */
    bool uninstantiated = false;
    /* [impl.clang] (and GCC): the temporaries that a default member
       initializer's own list binds a member's references to live until the
       constructor is left; not those of T{...} (clang alone) */
    bool keeps_temporaries() const
    {
        return by_default && !initializer->is_written_object();
    }
};

/* [class.base.init]/9, /13: the non-static data members of `c` that
   `constructor` (none: an implicit one) initializes, in order; of a union's
   variant members, the one a mem-initializer designates, else the one with a
   default member initializer ([class.union.anon]/1) */
class ConstructedMembers
{
  public:
    ConstructedMembers(Class c, Optional<Function> constructor)
        : c(c), constructor(constructor), member(c.members().begin()),
          designated(constructor && constructor->initializes_member_of(c))
    {
    }

    Optional<ConstructedMember> next()
    {
        bool union_ = c.key() == ClassKey::Union;
        while (member != c.members().end()) {
            Declaration d = *member;
            ++member;
            auto data = d.as_data_member();
            if (!data)
                continue;
            /* [ext:gnu_zero_length_array]: no element of a flexible array
               member is constructed */
            if (auto array = data->type().as_array();
                array && !array->has_bound())
                continue;
            Optional<Expression> written;
            if (constructor)
                written = constructor->member_initializer(d);
            Optional<Class> inner = data->anonymous_class();
            if (union_ && !written) {
                bool chosen = !designated && data->has_variant_initializer();
                if (designated && inner)
                    chosen = constructor->initializes_member_of(*inner);
                if (!chosen)
                    continue;
            }
            ConstructedMember made{.member = *data,
                                   .initializer = written,
                                   .anonymous = none_value};
            if (!written && !(union_ && designated)) {
                made.initializer = data->initializer_in(constructor);
                made.by_default = static_cast<bool>(made.initializer);
                made.uninstantiated =
                    data->initializer_instantiation() == Instantiation::Used;
            }
            if (!made.initializer)
                made.anonymous = inner;
            return made;
        }
        return none_value;
    }

  private:
    Class c;
    Optional<Function> constructor;
    decltype(std::declval<const Class &>().members().begin()) member;
    bool designated = false;
};

} // namespace cplusplus::sema2
