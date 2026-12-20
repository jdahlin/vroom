/*
 * type.h: [basic.types] the semantic model's types (doc/PLAN-sema2.md).
 *
 * So far a type is a fundamental type ([basic.fundamental]) alone: the
 * compound types ([basic.compound]) come with the first rule that needs one.
 */
#pragma once

#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/optional.h"

namespace cplusplus::sema2
{

class Type
{
  public:
    /* [basic.fundamental]: the fundamental type `which` */
    static Type fundamental(FundamentalType which)
    {
        return Type(which);
    }
    /* [basic.fundamental]/2: "There are five standard signed integer
       types": int is one */
    bool is_int() const
    {
        return which == FundamentalType::Int;
    }
    /* [basic.fundamental]/13: cv void */
    bool is_void() const
    {
        return which == FundamentalType::Void;
    }
    /* [basic.types]/5: "Incompletely-defined object types and cv void are
       incomplete types" */
    bool is_complete() const
    {
        return !is_void();
    }
    /* [basic.fundamental]/1, /9: the type as the standard spells it */
    const char *name() const
    {
        return fundamental_type_name(which);
    }
    /* [basic.types]: the two are the same type */
    friend bool operator==(Type a, Type b)
    {
        return a.which == b.which;
    }

  private:
    /* (Optional<Type>'s empty state alone) */
    template <typename T> friend class cplusplus::Optional;
    Type() = default;
    explicit Type(FundamentalType which) : which(which)
    {
    }
    FundamentalType which = FundamentalType::None;
};

} // namespace cplusplus::sema2
