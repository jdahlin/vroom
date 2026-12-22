/*
 * aggregate-elements.h: [dcl.init.aggr] the elements of an Aggregate
 * expression of a class, each with the initializer it was given: what
 * constant evaluation and lowering both walk.
 */
#pragma once

#include <utility>
#include "class.h"
#include "expression.h"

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
        auto written = member->default_initializer();
        return written && *written == initializer;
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

} // namespace cplusplus::sema2
