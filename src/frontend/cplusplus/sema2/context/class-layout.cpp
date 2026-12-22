/*
 * class-layout.cpp: a class's layout by the Itanium C++ ABI
 * (class-layout.h).
 */
#include "class-layout.h"

#include <algorithm>

namespace cplusplus::sema2
{

static uint64_t aligned(uint64_t offset, uint64_t alignment)
{
    return (offset + alignment - 1) / alignment * alignment;
}

/* [dcl.array]/1: the class of an array's elements, how many there are
   (every bound multiplied) and their size; a class type itself as one */
struct ClassElements {
    Class type;
    uint64_t count;
};
static Optional<ClassElements> class_elements(Type type)
{
    uint64_t count = 1;
    while (auto array = type.as_array()) {
        count *= array->bound();
        type = array->element();
    }
    auto inner = type.as_class();
    if (!inner)
        return none_value;
    return ClassElements{.type = *inner, .count = count};
}

/*
 * [abi:class-types] "POD for the purpose of layout": C++03's POD, an
 * aggregate of no base class, no virtual function, no private or
 * protected non-static data member, no default member initializer, its
 * members' classes PODs (the members' part comes as they are placed)
 */
ClassLayout::ClassLayout(Context &context, Class c)
    : context(context), c(c), union_(c.key() == ClassKey::Union),
      pod(c.bases().empty() && !c.is_polymorphic() &&
          (c.data_member_access() &
           ~static_cast<uint8_t>(MemberAccess::Public)) == 0 &&
          c.has_trivial_default_constructor())
{
    /* [dcl.align]/5: the strictest of its alignment-specifiers and what its
       subobjects need */
    if (uint32_t asked = c.symbol_attributes().alignment)
        alignment = asked;
}

/*
 * [abi:class-types] "Allocation of Members Other Than Virtual Bases": the
 * virtual table pointer, the non-virtual bases (the primary one first:
 * the model has one only as the first), then the data members, in
 * declaration order; then sizeof(C), align(C) and dsize(C).  Ported from
 * abi/itanium/layout.cpp's data_member and finalization.
 */
void ClassLayout::run()
{
    place_vptr();
    if (!place_bases() || !place_members() || too_many)
        return;
    finalize();
}

/* "If C is a dynamic class type: ... If C has no primary base class,
   allocate the virtual table pointer for C at offset zero, and set
   sizeof(C), align(C), and dsize(C) to the appropriate values for a
   pointer" */
void ClassLayout::place_vptr()
{
    if (!c.is_polymorphic() || c.primary_base())
        return;
    ObjectLayout pointer = context.pointer_layout();
    data_bits = pointer.size * 8;
    size = pointer.size;
    alignment = std::max(alignment, pointer.alignment);
}

bool ClassLayout::place_bases()
{
    /* (stops at the first the model does not lay out) */
    bool placed = true;
    for (BaseClass base : c.bases())
        placed = placed && place_base(base);
    return placed;
}

/* "If D is not an empty base class ...: Start at offset dsize(C),
   incremented if necessary for alignment to nvalign(D) ... Place D at
   this offset unless doing so would result in two components (direct or
   indirect) of the same type having the same offset"; "If D is an empty
   proper base class ...: First, attempt to place D at offset zero.  If
   unsuccessful (due to a component type conflict), proceed with attempts
   at dsize(C) as for non-empty bases" (nvsize is dsize: the model has no
   virtual base) */
bool ClassLayout::place_base(BaseClass base)
{
    Class type = base.base;
    /* (a base the model did not lay out leaves this one unlaid too) */
    if (type.alignment() == 0)
        return false;
    uint32_t nvalign = limited(type.alignment());
    alignment = std::max(alignment, nvalign);
    uint64_t start = aligned(data_bytes(), nvalign);
    if (type.is_empty() && !conflicts(type, 0))
        start = 0;
    uint64_t offset = free_offset(type, start, nvalign, 1, 0);
    record_empty(type, offset);
    holds = holds || type.holds_empty();
    base.place(context, offset);
    if (type.is_empty()) {
        size = std::max(size, offset + type.size());
        return true;
    }
    /* "update sizeof(C) to max (sizeof(C), offset(D)+nvsize(D))", "update
       dsize(C) to offset(D)+nvsize(D)": nvsize is what the base records
       as its data size (finalize) */
    data_bits = (offset + type.data_size()) * 8;
    size = std::max(size, offset + type.data_size());
    return true;
}

bool ClassLayout::place_members()
{
    bool placed = true;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (member)
            placed = placed && place_member(*member);
    }
    return placed;
}

/* "If D is any other data member, update dsize(C) to
   offset(D)+sizeof(D), align(C) to max (align(C), align(D))" (a union's
   all at 0) */
/* #pragma pack: no more than its limit */
uint32_t ClassLayout::limited(uint32_t wanted) const
{
    if (uint32_t limit = c.symbol_attributes().alignment_limit)
        return std::min(wanted, limit);
    return wanted;
}

/* [dcl.align]/5, [ext:gnu_attributes]: a packed member's or class's
   members have the alignment 1; alignas and aligned make it stricter.
   [impl.clang]: a packed class does not pack a member of a class that is
   no POD for layout and not packed itself */
ObjectLayout ClassLayout::member_layout(DataMember member,
                                        ObjectLayout natural) const
{
    ObjectLayout layout = natural;
    SymbolAttributes asked = member.symbol_attributes();
    bool packed = asked.packed;
    if (c.symbol_attributes().packed) {
        auto of = member.type().as_class();
        packed =
            !of || of->is_pod_for_layout() || of->symbol_attributes().packed;
    }
    if (packed)
        layout.alignment = 1;
    layout.alignment = limited(std::max(layout.alignment, asked.alignment));
    return layout;
}

bool ClassLayout::place_member(DataMember member)
{
    auto natural = context.layout(member.type());
    if (!natural)
        return false;
    ObjectLayout layout = member_layout(member, *natural);
    alignment = std::max(alignment, layout.alignment);
    pod = pod && member.is_pod_for_layout();
    if (member.bit_width()) {
        place_bit_field(member, layout);
        return true;
    }
    uint64_t offset = 0;
    auto elements = class_elements(member.type());
    if (!union_) {
        offset = aligned(data_bytes(), layout.alignment);
        if (elements)
            offset = free_offset(elements->type, offset, layout.alignment,
                                 elements->count, elements->type.size());
    }
    /* (a member's empty subobjects are not recorded: each later member
       begins past its end, and only the bases, placed before, can share
       an offset with them) */
    holds = holds || (elements && elements->type.holds_empty());
    member.place(context, offset);
    data_bits = std::max(data_bits, (offset + layout.size) * 8);
    size = std::max(size, offset + layout.size);
    return true;
}

/* "the bit-field is allocated as required by the base C ABI": "at the
   next available bit" when it fits in a unit of its type's size aligned
   to it, else at the next such unit (its width is at most its type's:
   [class.bit]) */
void ClassLayout::place_bit_field(DataMember member, ObjectLayout layout)
{
    uint8_t width = member.bit_width();
    uint64_t unit = layout.size * 8;
    uint64_t start = 0;
    if (!union_)
        start = data_bits;
    if (start / unit != (start + width - 1) / unit)
        start = aligned(start, unit);
    uint64_t unit_start = start / unit * unit;
    member.place_bit_field(context, unit_start / 8,
                           static_cast<uint8_t>(start - unit_start));
    data_bits = std::max(data_bits, start + width);
    size = std::max(size, data_bytes());
}

/* "After all such components have been allocated ...": sizeof(C) at
   least dsize(C), rounded up to align(C); a class of no data takes one
   byte ([intro.object]/8: a complete object has a nonzero size).  What a
   derived class may reuse after it (its nvsize as a base) is its extent
   before that rounding: dsize(C), or past it an empty base moved beyond
   the data ([impl.clang] the extent, not the ABI's dsize(C) alone: in
   struct C : B, D {} with D an empty base moved to 4 past B's int, a
   member of a class derived from C goes at 5); a POD's tail padding is
   not reused */
void ClassLayout::finalize()
{
    uint64_t data_size = std::max(size, data_bytes());
    uint64_t total = aligned(data_size, alignment);
    if (!total)
        total = alignment;
    if (pod)
        data_size = total;
    c.record_layout(context, {.size = total,
                              .alignment = alignment,
                              .data_size = data_size,
                              .pod_for_layout = pod,
                              .holds_empty = holds || c.is_empty()});
}

uint64_t ClassLayout::free_offset(Class type, uint64_t start, uint64_t step,
                                  uint64_t count, uint64_t stride)
{
    if (!type.holds_empty() || empty.empty())
        return start;
    /* (each element of an array is a component too) */
    if (count > element_limit) {
        too_many = true;
        return start;
    }
    uint64_t offset = start;
    for (;;) {
        bool clash = false;
        for (uint64_t i = 0; i < count && !clash; i++)
            clash = conflicts(type, offset + i * stride);
        if (!clash)
            return offset;
        offset += step;
    }
}

/* a component of class `type` at `at` would put an empty subobject where
   one of the same type already is (its own bases' and members' included;
   the model has no virtual base) */
bool ClassLayout::conflicts(Class type, uint64_t at) const
{
    /* (nothing recorded past `last`: no conflict there) */
    if (at > last || !type.holds_empty())
        return false;
    bool clash = false;
    if (type.is_empty())
        for (const EmptySubobject &placed : empty)
            clash = clash || (placed.offset == at &&
                              Declaration(placed.type) == Declaration(type));
    if (clash)
        return true;
    for (BaseClass base : type.bases())
        clash = clash || (base.base.holds_empty() &&
                          conflicts(base.base, at + base.offset));
    if (clash)
        return true;
    for (Declaration d : type.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto elements = class_elements(member->type());
        if (!elements || !elements->type.holds_empty())
            continue;
        /* (past `last`, no element conflicts) */
        for (uint64_t i = 0;
             i < elements->count && i < element_limit &&
             at + member->offset() + i * elements->type.size() <= last;
             i++)
            if (conflicts(elements->type,
                          at + member->offset() + i * elements->type.size()))
                return true;
    }
    return false;
}

void ClassLayout::record_empty(Class type, uint64_t at)
{
    if (!type.holds_empty())
        return;
    if (type.is_empty()) {
        if (empty.size() >= empty_limit) {
            too_many = true;
            return;
        }
        empty.append({.type = type, .offset = at});
        last = std::max(last, at);
    }
    for (BaseClass base : type.bases())
        if (base.base.holds_empty())
            record_empty(base.base, at + base.offset);
    for (Declaration d : type.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto elements = class_elements(member->type());
        if (!elements || !elements->type.holds_empty())
            continue;
        for (uint64_t i = 0; i < elements->count && i < element_limit; i++)
            record_empty(elements->type,
                         at + member->offset() + i * elements->type.size());
    }
}

} // namespace cplusplus::sema2
