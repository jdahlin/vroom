/*
 * type.h: [basic.types] the semantic model's types (doc/PLAN-sema2.md).
 *
 * A type is a fundamental type ([basic.fundamental]), a class, or a
 * compound type ([basic.compound]) interned in its storage: one record per
 * structurally distinct type, so two types are the same exactly when their
 * stored forms are (doc/PLAN-sema2.md, "Types").  Of the compound types,
 * pointers so far.
 */
#pragma once

#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/optional.h"
#include "declaration.h"

namespace cplusplus::sema2
{

class Class;

/* [basic.types]/1: the three forms a stored type has */
enum class TypeForm : uint8_t {
    /* [basic.fundamental]: `which` */
    Fundamental,
    /* [class.pre]/1: a class, by its declaration's index */
    Class,
    /* [basic.compound]/1: by its record's index in the storage's
       interned compound types */
    Compound,
};

/* a type as storage's records hold it, without the storage a Type
   carries for its rules (8 bytes, not a Type's 16) */
struct StoredType {
    TypeForm form = TypeForm::Fundamental;
    FundamentalType which = FundamentalType::None;
    /* (the form says which is there) */
    union Reference {
        Optional<DeclarationIndex> class_;
        Optional<CompoundTypeIndex> compound;
    } reference{.class_ = none_value};

    static StoredType fundamental(FundamentalType which)
    {
        return {.form = TypeForm::Fundamental, .which = which};
    }
    static StoredType of_class(DeclarationIndex declared)
    {
        return {.form = TypeForm::Class, .reference = {.class_ = declared}};
    }
    static StoredType compound(CompoundTypeIndex record)
    {
        return {.form = TypeForm::Compound, .reference = {.compound = record}};
    }
    /* the class's declaration, of a class type */
    Optional<DeclarationIndex> class_declaration() const
    {
        if (form != TypeForm::Class)
            return none_value;
        return reference.class_;
    }
    /* the compound type's record, of a compound type */
    Optional<CompoundTypeIndex> compound_record() const
    {
        if (form != TypeForm::Compound)
            return none_value;
        return reference.compound;
    }
    /* one storage's types: the same exactly when the forms and what they
       refer to are, interning having made one record per compound type */
    friend bool operator==(StoredType a, StoredType b)
    {
        if (a.form != b.form || a.which != b.which)
            return false;
        switch (a.form) {
        case TypeForm::Fundamental:
            return true;
        case TypeForm::Class:
            return a.reference.class_ == b.reference.class_;
        case TypeForm::Compound:
            return a.reference.compound == b.reference.compound;
        }
        return false;
    }
};

/* [basic.compound]/1: the kinds of compound type interned so far */
enum class CompoundKind : uint8_t {
    /* [dcl.ptr]: "pointer to T" */
    Pointer,
};

class PointerType;

/* a fundamental type, a class type ([basic.compound]/1.4) or a compound
   type of its storage */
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
    /* [dcl.ptr]/1: "pointer to" `pointee`, interned in `storage`, which a
       class or compound pointee must be of */
    static Type pointer_to(Storage &storage, Type pointee);
    /* the type a record holds, with the storage it is in: for storage
       alone, as Handle::index() */
    static Type bound(const Storage &storage, StoredType stored)
    {
        Type type;
        type.stored_ = stored;
        if (stored.form != TypeForm::Fundamental)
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
        return stored_.form == TypeForm::Fundamental &&
               stored_.which == FundamentalType::Int;
    }
    /* [basic.fundamental]/13: cv void */
    bool is_void() const
    {
        return stored_.form == TypeForm::Fundamental &&
               stored_.which == FundamentalType::Void;
    }
    /* [basic.fundamental]: which fundamental type (None: another form) */
    FundamentalType fundamental_type() const
    {
        return stored_.which;
    }
    /* the class, for a class type */
    Optional<Class> as_class() const;
    /* [dcl.ptr]: the pointer type's view, for a pointer type */
    Optional<PointerType> as_pointer() const;
    /* [basic.types]/1: which form it has */
    TypeForm form() const
    {
        return stored_.form;
    }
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
    /* (Optional<Type>'s empty state alone, and a projection's) */
    template <typename T> friend class cplusplus::Optional;
    friend class PointerType;
    Type() = default;
    explicit Type(FundamentalType which)
    {
        stored_.which = which;
    }
    /* the storage a class or compound type is in (none: a fundamental
       type, which needs none) */
    const Storage *home{};
    StoredType stored_;
};

/* [dcl.ptr]/1: a pointer type, "pointer to T" */
class PointerType
{
  public:
    /* T, the type pointed to */
    Type pointee() const;
    /* the pointer type itself */
    Type type() const
    {
        return pointer;
    }

  private:
    friend class Type;
    template <typename T> friend class cplusplus::Optional;
    PointerType() = default;
    explicit PointerType(Type pointer) : pointer(pointer)
    {
    }
    Type pointer;
};

} // namespace cplusplus::sema2
