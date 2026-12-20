/*
 * type.h: [basic.types] the semantic model's types (doc/PLAN-sema2.md).
 *
 * So far a type is a fundamental type ([basic.fundamental]) alone: the
 * compound types ([basic.compound]) come with the first rule that needs one.
 */
#pragma once

#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/optional.h"
#include "declaration.h"

namespace cplusplus::sema2
{

class Class;

/* a fundamental type or a class type ([basic.compound]/1.4) */
class Type
{
  public:
    /* [basic.fundamental]: the fundamental type `which` */
    static Type fundamental(FundamentalType which)
    {
        return Type(which);
    }
    /* [class.pre]/1: "A class is a type" */
    static Type of_class(Declaration declared);
    /* [basic.fundamental]/2: "There are five standard signed integer
       types": int is one */
    bool is_int() const
    {
        return !class_ && which == FundamentalType::Int;
    }
    /* [basic.fundamental]/13: cv void */
    bool is_void() const
    {
        return !class_ && which == FundamentalType::Void;
    }
    /* [basic.fundamental]: which fundamental type (None: a class type) */
    FundamentalType fundamental_type() const
    {
        return which;
    }
    /* the class, for a class type */
    Optional<Class> as_class() const;
    /* [basic.types]/5: "Incompletely-defined object types and cv void are
       incomplete types": a class declared but not (yet) defined, void */
    bool is_complete() const;
    /* [basic.types]: the two are the same type */
    friend bool operator==(Type a, Type b)
    {
        return a.which == b.which && a.class_ == b.class_;
    }

  private:
    /* (Optional<Type>'s empty state alone) */
    template <typename T> friend class cplusplus::Optional;
    Type() = default;
    explicit Type(FundamentalType which) : which(which)
    {
    }
    FundamentalType which = FundamentalType::None;
    Optional<Declaration> class_;
};

} // namespace cplusplus::sema2
