/* class-struct-plan.cpp: a class as a struct of bytes, from the analysis alone (class-struct-plan.h) */
#include <algorithm>

#include "frontend/cplusplus/class-struct-plan.h"

namespace cplusplus
{

static bool is_reference_type(const SemanticAnalysis &analysis, QualifiedType t)
{
    Type::Kind k = analysis.type_table[t.unqualified()].kind;
    return k == Type::Kind::LvalueReference || k == Type::Kind::RvalueReference;
}

/* the class's virtual bases by offset: [abi:class-types] III places them in
   inheritance graph order, not in the order of the list (clang's vbases()) */
static void virtual_bases_by_offset(const SemanticAnalysis &analysis,
                                    const Entity &x,
                                    OwnedArray<uint32_t> &placed)
{
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        auto at_index = placed.size();
        uint64_t offset =
            analysis
                .entity_table[analysis.class_virtual_bases
                                  [x.details().first_virtual_base + i]]
                .details()
                .offset;
        while (at_index &&
               analysis.entity_table[analysis.class_virtual_bases
                                         [x.details().first_virtual_base +
                                          placed[at_index - 1]]]
                       .details()
                       .offset > offset)
            at_index--;
        placed.append(0);
        for (uint32_t j = placed.size() - 1; j > at_index; j--)
            placed[j] = placed[j - 1];
        placed[at_index] = i;
    }
}

ClassStructPlan class_struct_plan(const SemanticAnalysis &analysis,
                                  EntityIndex e, bool data_only)
{
    const Entity &x = analysis.entity_table[e];
    ClassStructPlan plan;
    plan.whole = x.object_size();
    if (data_only)
        plan.whole = x.details().data_size;
    uint64_t end = 0;
    Optional<const DynamicClass &> dynamic =
        analysis.dynamic_of(analysis.class_of(e));
    if (dynamic && !dynamic->primary_base) {
        /* [abi:class-types] I: the virtual table pointer at offset 0 */
        plan.slots.append({.kind = ClassStructSlot::Kind::VirtualTablePointer});
        end = analysis.pointer_size();
    }
    auto padding = [&](uint64_t bytes) {
        plan.slots.append(
            {.kind = ClassStructSlot::Kind::Padding, .size = bytes});
    };
    if (!x.union_ && dynamic && dynamic->primary_base &&
        !dynamic->primary_is_virtual)
        plan.member_order.append(dynamic->primary_base);
    const sema::Class planned = analysis.class_of(e);
    for (sema::Field member : planned.members()) {
        if (!x.union_ && dynamic && !dynamic->primary_is_virtual &&
            member == dynamic->primary_base)
            continue;
        plan.member_order.append(member);
    }
    for (uint32_t i = 0; i < plan.member_order.size(); i++) {
        EntityIndex member = plan.member_order[i];
        const Entity &m = analysis.entity_table[member];
        uint64_t size = analysis.size_of_type(m.type);
        uint64_t align = analysis.alignment_of_type(m.type);
        if (is_reference_type(analysis, m.type)) {
            /* a pointer in the C struct */
            size = analysis.pointer_size();
            align = size;
        }
        if (m.gnu_flags.has(GnuFlag::Packed))
            align = 1;
        align = std::max<uint64_t>(m.details().alignment, align);
        TailUse tail = TailUse::Whole;
        if (!x.union_ && !m.bit_field) {
            uint64_t natural = end;
            if (align)
                natural = (end + align - 1) / align * align;
            if (m.details().offset > natural && m.details().offset > end)
                padding(m.details().offset - end);
            /* the next member placed inside this base's tail padding */
            uint64_t next = x.object_size();
            if (i + 1 < plan.member_order.size())
                next = analysis.entity_table[plan.member_order[i + 1]]
                           .details()
                           .offset;
            if (m.base_subobject) {
                const Entity &of =
                    analysis.entity_table
                        [analysis.type_table[m.type.unqualified()].entity];
                if (of.details().virtual_base_count) {
                    /* a base with virtual bases: its non-virtual part
                       ([abi:class-types] nvsize), its virtual bases the
                       class's own */
                    size = of.details().nv_size;
                    align = of.details().nv_alignment;
                    tail = TailUse::NonVirtualPart;
                } else if (next < m.details().offset + size) {
                    size = of.details().data_size;
                    tail = TailUse::DataOnly;
                }
            }
        }
        int32_t width = -1;
        if (m.bit_field)
            width = m.details().bit_width;
        uint32_t field_align = m.details().alignment;
        if (tail != TailUse::Whole)
            /* the base without its tail padding: its alignment */
            field_align = static_cast<uint32_t>(align);
        plan.slots.append({.kind = ClassStructSlot::Kind::Member,
                           .tail = tail,
                           .member = member,
                           .ordinal = i,
                           .alignment = field_align,
                           .packed = m.gnu_flags.has(GnuFlag::Packed),
                           .width = width});
        if (m.bit_field)
            end = (m.details().bit_offset + m.details().bit_width + 7) / 8;
        else if (m.details().offset + size > end)
            end = m.details().offset + size;
    }
    /* [abi:class-types] III: the virtual bases of a complete object, each
       its non-virtual part (an empty one has no bytes); no C name refers
       to them, the lowering reaches them through their offsets */
    OwnedArray<uint32_t> placed;
    virtual_bases_by_offset(analysis, x, placed);
    for (uint32_t i : placed) {
        const Entity &v =
            analysis.entity_table[analysis.class_virtual_bases
                                      [x.details().first_virtual_base + i]];
        const Entity &of =
            analysis
                .entity_table[analysis.type_table[v.type.unqualified()].entity];
        if (analysis.empty_class(analysis.class_of(
                analysis.type_table[v.type.unqualified()].entity)))
            continue;
        if (v.details().offset > end)
            padding(v.details().offset - end);
        plan.slots.append({.kind = ClassStructSlot::Kind::VirtualBase,
                           .ordinal = i,
                           .size = of.details().nv_size,
                           .alignment = of.details().nv_alignment});
        end = v.details().offset + of.details().nv_size;
    }
    if (!x.member_count && !end) {
        plan.no_data = true;
        /* [intro.object]/8: an empty class is one byte, a C struct without
           members none: a char of padding */
        plan.slots.append({.kind = ClassStructSlot::Kind::Empty});
        end = 1;
    }
    if (!x.union_ && end < plan.whole) {
        /* the C struct's size, rounded to its alignment, may fall short of
           the class's: padding at the end where it would */
        uint64_t rounded = end;
        if (x.details().alignment)
            rounded = (end + x.details().alignment - 1) /
                      x.details().alignment * x.details().alignment;
        if (data_only || rounded < plan.whole)
            padding(plan.whole - end);
    }
    return plan;
}

} // namespace cplusplus
