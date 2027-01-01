/*
 * subobject.h: the subobjects of an object of constant evaluation, found
 * by their offset and type (memory.h): what an address alone does not say
 * is which array it is an element of ([expr.add]/4) and whether it is in
 * the active member of a union ([class.union]/2).
 */
#pragma once

#include "../context.h"
#include "memory.h"

namespace cplusplus::sema
{

/* how many union objects one of `type` has (each element's, each
   member's), which number them in order; none: more than are kept */
Optional<uint32_t> union_objects(Type type);
inline constexpr uint32_t unkept_unions = 1U << 30;
/* Class::union_objects of `c`, its subobjects' classes counted (more than
   are kept: the count stays past the limit) */
uint32_t count_union_objects(Class c);
/* the types of one object read as the other is no reinterpretation: the
   same but for cv, or both pointers ([conv.qual]/2: similar types) */
bool same_object_type(Type a, Type b);
/* a value held in 64 bits: arithmetic, enumeration, pointer,
   std::nullptr_t, or pointer to member (member-pointer-value.h) */
bool is_scalar_value(Type type);
/* [dcl.init]/8: value-initializing an object of `type` leaves zero bytes
   and runs nothing ([abi:data-member-pointers]: a null pointer to data
   member is -1, no zero) */
bool zero_initializes(Type type);

/* whether an object's bytes hold a value of `type` as a pointer's are held
   (ConstantMemory::held_address): a pointer, a reference, and a pointer to
   data member of fewer bytes than its value */
bool holds_address(const Context &context, Type type);

/* the value of the scalar of `type` at `offset` (`bit_field`: of that
   member), one of 64 bits at most: a float's as the double it is */
ConstantValue value_at(const Context &context, const ConstantView &view,
                       uint32_t offset, Type type,
                       Optional<DataMember> bit_field);

/* the subobject of a type at an offset */
struct FoundSubobject {
    /* the array it is an element of: where its first element is and how
       many it has (any other object: itself, one, [expr.add]/4's note; none
       known: an array of unknown bound) */
    uint32_t first = 0;
    Optional<uint64_t> count = 1U;
    /* the number of its own first union */
    uint32_t union_ = 0;
    /* the union members on the way to it (ConstantAddress::union_path) */
    uint32_t path = 0;
    /* the innermost union it is in: which, where, the member's position and
       whether it is that member itself */
    Optional<Class> holder;
    uint32_t holder_offset = 0;
    uint16_t holder_position = 0;
    bool holds_whole = false;
    /* not there: it is in a member of this union that is not active */
    Optional<Class> inactive;
};
/* the subobject of type `target` at `offset` of an object of type `root`;
   `active` its unions' active members (none: any member); `through` the
   members on the way to it (ConstantAddress::union_path; none: any) */
bool find_subobject(const Context &context, Type root, uint32_t offset,
                    Type target, Optional<const uint16_t &> active,
                    FoundSubobject &found,
                    Optional<uint32_t> through = none_value);

/* the types of the objects that begin at `offset` of an object of type `root`
   (past_end: that end there), the outermost first: an array, its first
   element, that one's first member ([intro.object]/2) */
void objects_at(const Context &context, Type root, uint32_t offset,
                bool past_end, OwnedArray<Type> &found);

/* what a pointer designates of an object: a subobject of `type` at
   `offset` */
struct Designated {
    uint32_t offset = 0;
    Type type;
};
/* where the ways to two subobjects of one object part: at two elements of an
   array or two members of one access, or one is in the other (None); at two
   base classes, a base class and a member, or members of different access */
enum class Divergence : uint8_t { None, Bases, BaseAndMember, Access };
Divergence divergence(const Context &context, Type root, Designated a,
                      Designated b);

/* a step from an object to a subobject of it: a member, a base class, or an
   array's element */
struct DesignatorStep {
    Optional<DataMember> member;
    Optional<Class> base;
    uint32_t element = 0;
};
/* the way from an object of type `root` to `wanted` of it (false: none).
   `past_end`: to where `wanted` begins from the end of the object before it;
   false when an array's last step says so.  `through` as find_subobject's */
bool designator_steps(const Context &context, Type root, Designated wanted,
                      bool &past_end, uint32_t through,
                      OwnedArray<DesignatorStep> &steps);

/* [impl.clang] designator_steps as a template argument is printed: ".q.y",
   "[1]", ".S::a" of a base class S */
void append_designator(const Context &context, DiagnosticText &out, Type root,
                       Designated wanted, bool past_end, uint32_t through);

/* [expr.const]/5.8: "a non-volatile object ... that is usable in constant
   expressions" (/4: "a non-mutable subobject"): the subobject of type
   `target` at `offset` of a `root` is, or has, a mutable one */
/* whether an object of the type has a mutable subobject */
bool has_mutable(Type type);
bool holds_value(Type type);
bool reads_mutable(const Context &context, Type root, uint32_t offset,
                   Type target);

/* a place in an object that holds a value of its own */
struct ValuePlace {
    enum class Kind : uint8_t {
        Scalar,
        BitField,
        /* a run of arithmetic elements, `count` of them */
        Elements,
        Reference,
        VirtualTablePointer
    };
    Kind kind = Kind::Scalar;
    uint32_t offset = 0;
    Type type;
    uint64_t count = 1;
    Optional<DataMember> member;
    bool is_mutable = false;
};

/* every place of an object of `type` at `offset`, in order, to
   `visit(ValuePlace)`, false to stop; of a union, its active member's
   (`unions`: the number of the first) */
template <class Visit>
bool each_value(const Context &context, Type type, uint32_t offset,
                const ConstantView &view, uint32_t &unions, bool is_mutable,
                Visit &visit);

template <class Visit>
bool each_member_value(const Context &context, Class c, uint32_t offset,
                       const ConstantView &view, uint32_t &unions,
                       bool is_mutable, Visit &visit)
{
    Optional<uint16_t> active;
    if (c.key() == ClassKey::Union)
        active = view.active[unions++];
    if (c.is_polymorphic() && !c.primary_base() &&
        !visit(ValuePlace{.kind = ValuePlace::Kind::VirtualTablePointer,
                          .offset = offset,
                          .type = Type::of_class(c)}))
        return false;
    for (BaseClass base : c.bases())
        if (!each_member_value(context, base.base,
                               offset + static_cast<uint32_t>(base.offset),
                               view, unions, is_mutable, visit))
            return false;
    uint16_t position = 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type type = member->type();
        position++;
        if (active && *active != position) {
            unions += union_objects(type).value_or(0);
            continue;
        }
        uint32_t at = offset + static_cast<uint32_t>(member->offset());
        bool changes = is_mutable || member->is_mutable();
        bool more = false;
        if (member->bit_width())
            more = visit(ValuePlace{.kind = ValuePlace::Kind::BitField,
                                    .offset = at,
                                    .type = type,
                                    .member = *member,
                                    .is_mutable = changes});
        else
            more = each_value(context, type, at, view, unions, changes, visit);
        if (!more)
            return false;
    }
    return true;
}

template <class Visit>
bool each_value(const Context &context, Type type, uint32_t offset,
                const ConstantView &view, uint32_t &unions, bool is_mutable,
                Visit &visit)
{
    /* [ext:clang_atomic]: an _Atomic object is read as its T */
    type = type.atomic_value();
    if (auto c = type.as_class())
        return each_member_value(context, *c, offset, view, unions, is_mutable,
                                 visit);
    if (auto array = type.as_array()) {
        if (!array->has_bound())
            return true;
        Type element = array->element();
        if (element.is_arithmetic() || element.is_enumeration())
            return visit(ValuePlace{.kind = ValuePlace::Kind::Elements,
                                    .offset = offset,
                                    .type = element,
                                    .count = array->bound(),
                                    .is_mutable = is_mutable});
        auto layout = context.layout(element);
        for (uint64_t i = 0; layout && i < array->bound(); i++)
            if (!each_value(context, element,
                            offset + static_cast<uint32_t>(i * layout->size),
                            view, unions, is_mutable, visit))
                return false;
        return true;
    }
    /* (a boolean vector's bytes) */
    if (auto vector = type.as_vector()) {
        Type element = vector->element();
        uint32_t count = vector->lanes();
        if (is_bool_vector(*vector)) {
            element = Type::fundamental(FundamentalType::UnsignedChar);
            count = static_cast<uint32_t>(context.layout(type)->size);
        }
        return visit(ValuePlace{.kind = ValuePlace::Kind::Elements,
                                .offset = offset,
                                .type = element,
                                .count = count,
                                .is_mutable = is_mutable});
    }
    if (auto complex = type.as_complex())
        return visit(ValuePlace{.kind = ValuePlace::Kind::Elements,
                                .offset = offset,
                                .type = complex->part(),
                                .count = 2,
                                .is_mutable = is_mutable});
    ValuePlace::Kind kind = ValuePlace::Kind::Scalar;
    if (type.as_reference())
        kind = ValuePlace::Kind::Reference;
    return visit(ValuePlace{.kind = kind,
                            .offset = offset,
                            .type = type,
                            .is_mutable = is_mutable});
}

/* [class.bit]: the bytes a bit-field's bits are in, from its offset
   (object.cpp) */
uint32_t bit_field_bytes(DataMember member);
/* the value in them of one whose type has more than 128 bits */
common::BigInteger big_field_bits(const uint8_t *bytes, DataMember member,
                                  bool is_signed);
/* the bytes of `type` that are its own (a base class subobject's tail padding
   may be another's) */
uint32_t own_size(const Context &context, Type type);
/* ... and those bytes given `value`, the other bits kept */
void set_bit_field(const Context &context, uint8_t *bytes, DataMember member,
                   ConstantValue value);
/* the bits of the byte `i` of them that are its own */
uint8_t bit_field_mask(DataMember member, uint32_t i);

} // namespace cplusplus::sema
