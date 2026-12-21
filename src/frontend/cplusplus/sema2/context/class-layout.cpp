/*
 * class-layout.cpp: a class's layout by the Itanium C++ ABI
 * (class-layout.h).
 */
#include "class-layout.h"

#include <algorithm>

namespace cplusplus::sema2
{

/*
 * [abi:class-types] II, IV for a class of no base class and no virtual
 * function (what the model has): each non-static data member in
 * declaration order at the next offset its alignment allows after the
 * ones before it (a union's all at 0), a reference as a pointer; the size
 * the end of the last, rounded up to the class's alignment, the largest
 * of its members'; a class of no data member takes one byte
 * ([intro.object]/8: a complete object has a nonzero size).  Ported from
 * abi/itanium/layout.cpp's data_member and finalization.
 */
/* [abi:class-types]: a subobject of class `placed` at offset zero would
   share it with an empty base there of a related type (the same, a base
   of it, or one derived from it): Itanium moves it, the model does not
   lay it out */
bool ClassLayout::overlaps_empty(const OwnedArray<Class> &empty_at_zero,
                                 Class placed)
{
    bool overlaps = false;
    for (const Class &empty : empty_at_zero)
        overlaps = overlaps || Declaration(empty) == Declaration(placed) ||
                   placed.derives_from(empty) || empty.derives_from(placed);
    return overlaps;
}

void ClassLayout::lay_out(Class c)
{
    bool union_ = c.key() == ClassKey::Union;
    /* (in bits: a bit-field ends within a byte) */
    uint64_t data_bits = 0;
    uint32_t alignment = 1;
    /* [abi:class-types]: "If C is a dynamic class type: ... If C has
       no primary base class, allocate the virtual table pointer for C at
       offset zero, and set sizeof(C), align(C), and dsize(C) to the
       appropriate values for a pointer" */
    if (c.is_polymorphic() && !c.primary_base()) {
        data_bits = 64;
        alignment = 8;
    }
    /* [abi:class-types]: the non-virtual bases first, in declaration
       order: an empty one at offset zero, another at the data size
       rounded up to its alignment, which then grows by its data size
       (dsize: a base's tail padding is reused unless it is a POD for
       layout).  An empty base that a subobject of a related type at
       offset zero would move is not laid out (the model refuses it) */
    OwnedArray<Class> empty_at_zero;
    BaseIndex at = context.storage
                       .classes[context.storage.declarations[c.index()]
                                    .detail.class_record()]
                       .first_base;
    for (BaseClass base : c.bases()) {
        BaseRecord &record = context.storage.bases[at];
        at = at.after(1);
        /* (a base the model did not lay out leaves this one unlaid too) */
        if (base.base.alignment() == 0)
            return;
        alignment = std::max(alignment, base.base.alignment());
        if (base.base.is_empty()) {
            if (overlaps_empty(empty_at_zero, base.base))
                return;
            empty_at_zero.append(base.base);
            record.offset = 0;
            continue;
        }
        uint64_t offset = ((data_bits + 7) / 8 + base.base.alignment() - 1) /
                          base.base.alignment() * base.base.alignment();
        if (offset == 0 && overlaps_empty(empty_at_zero, base.base))
            return;
        record.offset = offset;
        data_bits = (offset + base.base.data_size()) * 8;
    }
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto placed = context.layout(member->type());
        if (!placed)
            return;
        Storage::VariableRecord &record =
            context.storage
                .variables[context.storage.declarations[member->index()]
                               .detail.variable_record()];
        alignment = std::max(alignment, placed->alignment);
        /* [abi:class-types]: a bit-field "is allocated starting at the
           next available bit" when it fits in a unit of its type's size
           aligned to it, else at the next such unit (its width is at most
           its type's: [class.bit]) */
        if (uint8_t width = member->bit_width()) {
            uint64_t unit = placed->size * 8;
            uint64_t start = 0;
            if (!union_)
                start = data_bits;
            if (start / unit != (start + width - 1) / unit)
                start = (start + unit - 1) / unit * unit;
            uint64_t unit_start = start / unit * unit;
            record.value = unit_start / 8;
            record.bit_shift = static_cast<uint8_t>(start - unit_start);
            data_bits = std::max(data_bits, start + width);
            continue;
        }
        uint64_t offset = 0;
        if (!union_)
            offset = ((data_bits + 7) / 8 + placed->alignment - 1) /
                     placed->alignment * placed->alignment;
        Type element = member->type();
        while (auto array = element.as_array())
            element = array->element();
        if (auto inner = element.as_class();
            inner && offset == 0 && overlaps_empty(empty_at_zero, *inner))
            return;
        record.value = offset;
        data_bits = std::max(data_bits, (offset + placed->size) * 8);
    }
    uint64_t data_size = (data_bits + 7) / 8;
    uint64_t size = (data_size + alignment - 1) / alignment * alignment;
    if (!size)
        size = alignment;
    Storage::ClassRecord &record =
        context.storage.classes[context.storage.declarations[c.index()]
                                    .detail.class_record()];
    record.size = size;
    record.alignment = alignment;
    /* [abi:class-types] "POD for the purpose of layout": C++03's POD, an
       aggregate of no base class, no private or protected non-static data
       member, no default member initializer, its members' classes PODs */
    bool pod = c.bases().empty() &&
               (c.data_member_access() &
                ~static_cast<uint8_t>(MemberAccess::Public)) == 0 &&
               c.has_trivial_default_constructor();
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type element = member->type();
        while (auto array = element.as_array())
            element = array->element();
        if (auto inner = element.as_class())
            pod = pod && inner->is_pod_for_layout();
    }
    record.pod_for_layout = pod;
    record.data_size = data_size;
    if (pod)
        record.data_size = size;
}

} // namespace cplusplus::sema2
