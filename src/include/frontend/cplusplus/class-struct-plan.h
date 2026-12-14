#ifndef VCC_CPLUSPLUS_CLASS_STRUCT_PLAN_H
#define VCC_CPLUSPLUS_CLASS_STRUCT_PLAN_H

/*
 * A class as a struct of bytes, from the analysis alone (doc/PLAN-cxx-emit.md
 * U2c): the slots of its non-static data members, its non-empty base class
 * subobjects, the virtual table pointer, the virtual bases and the padding the
 * Itanium layout puts between them ([abi:class-types]), in order.  What a
 * slot's type is stays with the caller.
 */

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* what a base class subobject's slot holds */
enum class TailUse : uint8_t {
    Whole,          /* the member's own type */
    NonVirtualPart, /* [abi:class-types] nvsize bytes: a base with virtual bases */
    DataOnly, /* the base without its tail padding, which the next member reuses */
};

struct ClassStructSlot {
    enum class Kind : uint8_t {
        VirtualTablePointer,
        Member,      /* a member or base class subobject: member, ordinal */
        Padding,     /* size bytes */
        VirtualBase, /* the non-virtual part of a virtual base: ordinal, size */
        Empty, /* an empty class's one byte, which a C struct has no member for */
    };
    Kind kind = Kind::Member;
    TailUse tail = TailUse::Whole;
    EntityIndex member;
    /* a Member: its index in the class's member order; a VirtualBase: its
       index in the class's list of them (the names __base<i>, __vbase<i>) */
    uint32_t ordinal = 0;
    uint64_t size = 0;      /* Padding and VirtualBase */
    uint32_t alignment = 0; /* the C field's, 0: its type's */
    bool packed = false;
    int32_t width = -1; /* a bit-field's width, else -1 */
};

struct ClassStructPlan {
    OwnedArray<ClassStructSlot> slots;
    /* the members in the order of their slots: a primary base first */
    OwnedArray<EntityIndex> member_order;
    uint64_t whole = 0;   /* the struct's size */
    bool no_data = false; /* an Empty slot stands for the class */
};

/* class e (complete, with a size); data_only: the class without its tail
   padding, as a base whose tail a member reuses */
ClassStructPlan class_struct_plan(const SemanticAnalysis &analysis,
                                  EntityIndex e, bool data_only);

} // namespace cplusplus

#endif
