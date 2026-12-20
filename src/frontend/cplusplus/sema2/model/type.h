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

/* a type as storage's records hold it: the fundamental type, or the class
   by its declaration's index, without the storage a Type carries for its
   rules (8 bytes, not a Type's 16) */
struct StoredType {
    Optional<DeclarationIndex> class_;
    FundamentalType which = FundamentalType::None;
    friend bool operator==(StoredType, StoredType) = default;
};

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
    /* the type a record holds, with the storage it is in: for storage
       alone, as Handle::index() */
    static Type bound(const Storage &storage, StoredType stored)
    {
        Type type;
        type.stored_ = stored;
        if (stored.class_)
            type.home = &storage;
        return type;
    }
    /* what a record holds of it */
    StoredType stored() const
    {
        return stored_;
    }
    /* [basic.fundamental]/2: "There are five standard signed integer
       types": int is one */
    bool is_int() const
    {
        return !stored_.class_ && stored_.which == FundamentalType::Int;
    }
    /* [basic.fundamental]/13: cv void */
    bool is_void() const
    {
        return !stored_.class_ && stored_.which == FundamentalType::Void;
    }
    /* [basic.fundamental]: which fundamental type (None: a class type) */
    FundamentalType fundamental_type() const
    {
        return stored_.which;
    }
    /* the class, for a class type */
    Optional<Class> as_class() const;
    /* [basic.types]/5: "Incompletely-defined object types and cv void are
       incomplete types": a class declared but not (yet) defined, void */
    bool is_complete() const;
    /* [basic.types]: the two are the same type: a class is its
       declaration's index in its storage, so the same index in another
       storage is another class (a fundamental type has no storage) */
    friend bool operator==(Type a, Type b)
    {
        return a.home == b.home && a.stored_ == b.stored_;
    }

  private:
    /* (Optional<Type>'s empty state alone) */
    template <typename T> friend class cplusplus::Optional;
    Type() = default;
    explicit Type(FundamentalType which)
    {
        stored_.which = which;
    }
    /* the storage a class type's declaration is in (none: a fundamental
       type, which needs none) */
    const Storage *home{};
    StoredType stored_;
};

} // namespace cplusplus::sema2
