/*
 * microsoft-layout.cpp: [abi:class-types] as Microsoft's compiler lays a
 * class out ([ext:microsoft_declspec] targets): clang's
 * MicrosoftRecordLayoutBuilder, without virtual bases.  The virtual table
 * pointer of a class that has none from a base is put in front of what was
 * placed, so everything is placed as though it were not there and moved by
 * its size, known once the alignments are.
 */
#include <algorithm>
#include <stdint.h>

#include "class-layout.h"

namespace cplusplus::sema2
{

static uint64_t rounded(uint64_t offset, uint32_t alignment)
{
    return (offset + alignment - 1) / alignment * alignment;
}

/* a virtual table pointer of its own: no base lends one */
static bool own_virtual_pointer(Class c)
{
    bool own = c.is_dynamic();
    for (BaseClass base : c.bases())
        own = own && !base.base.is_dynamic();
    return own;
}

MicrosoftClassLayout::MicrosoftClassLayout(Context &context, Class c)
    : context(context), c(c), union_(c.key() == ClassKey::Union)
{
    SymbolAttributes of_class = c.symbol_attributes();
    /* (Microsoft's ignores a #pragma pack wider than a pointer) */
    if (of_class.alignment_limit &&
        of_class.alignment_limit <= context.pointer_layout().alignment)
        limit = of_class.alignment_limit;
    if (of_class.packed)
        limit = 1;
}

uint32_t MicrosoftClassLayout::capped(uint32_t wanted) const
{
    if (limit)
        return std::min(wanted, limit);
    return wanted;
}

void MicrosoftClassLayout::run()
{
    bool own = own_virtual_pointer(c);
    ObjectLayout pointer = context.pointer_layout();
    if (own)
        alignment = capped(pointer.alignment);
    if (!place(0))
        return;
    uint64_t shift = 0;
    if (own)
        shift = rounded(pointer.size, std::max(required, alignment));
    /* (once more, to record every offset moved) */
    if (shift && !place(shift))
        return;
    finalize(shift);
}

/* the bases and the members, their offsets recorded `shift` further on */
bool MicrosoftClassLayout::place(uint64_t shift)
{
    size = 0;
    previous = none_value;
    in_unit = false;
    ends_with_empty = false;
    leads_with_empty = false;
    return place_bases(shift) && place_members(shift);
}

/* the bases with a virtual table pointer in order, the first of them the
   primary one, then the others: what leads the class is the first placed's */
bool MicrosoftClassLayout::place_bases(uint64_t shift)
{
    bool placed = true;
    bool first = true;
    for (bool dynamic : {true, false})
        for (BaseClass base : c.bases()) {
            if (base.base.is_dynamic() != dynamic)
                continue;
            if (first)
                leads_with_empty = base.base.leads_with_empty();
            first = false;
            placed = placed && place_base(base, shift);
        }
    return placed;
}

/* a byte between a base that ends with a subobject of no bytes and one that
   leads with one */
bool MicrosoftClassLayout::place_base(BaseClass base, uint64_t shift)
{
    Class type = base.base;
    /* (a base the model did not lay out leaves this one unlaid too) */
    if (type.alignment() == 0)
        return false;
    if (previous && previous->ends_with_empty() && type.leads_with_empty())
        size++;
    ends_with_empty = type.ends_with_empty();
    uint32_t wanted = capped(type.alignment());
    alignment = std::max(alignment, wanted);
    required = std::max(required, type.required_alignment());
    size = rounded(size, std::max(wanted, type.required_alignment()));
    base.place(context, shift + size);
    size += type.nonvirtual_size();
    previous = type;
    return true;
}

bool MicrosoftClassLayout::place_members(uint64_t shift)
{
    auto unnamed = c.first_unnamed_bit_field();
    bool placed = true;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        placed = placed && place_unnamed(unnamed, *member, shift);
        placed = placed && place_member(*member, shift);
    }
    return placed && place_unnamed(unnamed, none_value, shift);
}

/* the unnamed bit-fields written before `member` (all that are left, given
   none): one of width zero ends the unit of the bit-field before it, and
   says nothing anywhere else */
bool MicrosoftClassLayout::place_unnamed(Optional<UnnamedBitFieldIndex> &cursor,
                                         Optional<DataMember> member,
                                         uint64_t shift)
{
    while (cursor) {
        auto at = cursor;
        UnnamedBitField field = c.next_unnamed_bit_field(at);
        if (member && member->index().precedes(field.before))
            break;
        auto written = *cursor;
        cursor = at;
        auto of =
            bit_field(field.type, field.width, field.alignment, field.packed);
        if (!of)
            return false;
        uint64_t bit = 0;
        if (of->width) {
            Placed placed = place_bit_field(*of);
            bit = placed.unit * 8 + placed.shift;
        } else {
            end_unit(*of);
            if (!union_)
                bit = size * 8;
        }
        c.place_unnamed_bit_field(context, written, shift * 8 + bit);
    }
    return true;
}

/* __declspec(align) and alignas raise a bit-field's alignment, not what the
   class requires */
Optional<MicrosoftClassLayout::BitField>
MicrosoftClassLayout::bit_field(Type type, uint32_t width, uint32_t asked,
                                bool packed)
{
    auto natural = context.layout(type);
    if (!natural)
        return none_value;
    uint32_t wanted = capped(natural->alignment);
    if (packed)
        wanted = 1;
    return BitField{
        .type = {.size = natural->size, .alignment = std::max(wanted, asked)},
        .width = width};
}

/* in the unit of the bit-field before it when the types' sizes are the same
   and it fits, else in a unit of its own type's size; every one of a union
   at its start, which [impl.clang] does not align the union to */
MicrosoftClassLayout::Placed
MicrosoftClassLayout::place_bit_field(const BitField &field)
{
    uint64_t bits = field.type.size * 8;
    if (!union_ && in_unit && unit_size == field.type.size &&
        field.width <= bits_left) {
        Placed found{.unit = size - unit_size,
                     .shift = static_cast<uint8_t>(bits - bits_left)};
        bits_left -= field.width;
        return found;
    }
    in_unit = true;
    unit_size = field.type.size;
    if (union_) {
        size = std::max(size, field.type.size);
        return {};
    }
    uint64_t unit = rounded(size, field.type.alignment);
    size = unit + field.type.size;
    alignment = std::max(alignment, field.type.alignment);
    bits_left = bits - field.width;
    return {.unit = unit};
}

void MicrosoftClassLayout::end_unit(const BitField &field)
{
    if (!in_unit)
        return;
    in_unit = false;
    if (union_) {
        size = std::max(size, field.type.size);
        return;
    }
    size = rounded(size, field.type.alignment);
    alignment = std::max(alignment, field.type.alignment);
}

/* a member's type's alignment under the limit, raised by what it and its
   class type require */
bool MicrosoftClassLayout::place_member(DataMember member, uint64_t shift)
{
    SymbolAttributes asked = member.symbol_attributes();
    /* [impl.clang]: a typedef-name's aligned is required as the member's */
    asked.alignment = std::max(asked.alignment, asked.alias_alignment);
    if (member.bit_width()) {
        auto of = bit_field(member.type(), member.bit_width(), asked.alignment,
                            asked.packed);
        if (!of)
            return false;
        Placed at = place_bit_field(*of);
        /* (one the model reads by bytes is named by the byte it begins
           in) */
        if (member.is_packed_bit_field())
            at = {.unit = at.unit + at.shift / 8u,
                  .shift = static_cast<uint8_t>(at.shift % 8u)};
        member.place_bit_field(context, shift + at.unit, at.shift);
        return true;
    }
    auto natural = context.layout(member.type());
    if (!natural)
        return false;
    in_unit = false;
    uint32_t demanded = asked.alignment;
    if (auto of = member.element_type().as_class()) {
        ends_with_empty = of->ends_with_empty();
        demanded = std::max(demanded, of->required_alignment());
        /* (an empty one under msvc::no_unique_address shares its place:
           not placed yet) */
        if (member.is_overlapping() && of->is_empty())
            return false;
    }
    required = std::max({required, demanded, uint32_t{1}});
    uint32_t wanted = capped(natural->alignment);
    if (asked.packed)
        wanted = 1;
    wanted = std::max(wanted, demanded);
    alignment = std::max(alignment, wanted);
    uint64_t offset = 0;
    if (!union_)
        offset = rounded(size, wanted);
    member.place(context, shift + offset);
    size = std::max(size, offset + natural->size);
    return true;
}

/* sizeof rounded to what is aligned and required; a class of no bytes is as
   big as it is aligned, and takes none as a base */
void MicrosoftClassLayout::finalize(uint64_t shift)
{
    uint64_t taken = rounded(shift + size, capped(alignment));
    /* (the class's own __declspec(align) and alignas come in here: they move
       nothing within it) */
    required = std::max(required, c.symbol_attributes().alignment);
    alignment = std::max(alignment, required);
    uint64_t total = rounded(taken, std::max(capped(alignment), required));
    if (!total) {
        total = alignment;
        ends_with_empty = true;
        leads_with_empty = true;
    }
    c.record_layout(context, {.size = total,
                              .alignment = alignment,
                              .data_size = total,
                              .holds_empty = c.is_empty(),
                              .nonvirtual_size = taken,
                              .nonvirtual_alignment = alignment,
                              .required_alignment = required,
                              .ends_with_empty = ends_with_empty,
                              .leads_with_empty = leads_with_empty});
}

} // namespace cplusplus::sema2
