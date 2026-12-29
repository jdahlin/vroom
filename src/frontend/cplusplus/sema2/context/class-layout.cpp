/*
 * class-layout.cpp: a class's layout by the Itanium C++ ABI
 * (class-layout.h).
 */
module;

#include <utility>
#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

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

/* [dcl.fct.def.default]/5: "A function is user-provided if it is
   user-declared and not explicitly defaulted or deleted on its first
   declaration" (the declaration in the class, before any outside it) */
static bool user_provided(Function f)
{
    return !f.is_implicit() && !f.is_deleted() && !f.is_defaulted();
}

/* [class.copy.assign]/1: "a non-template non-static member function of class
   X with exactly one parameter of type X, X&, const X&, volatile X&, or
   const volatile X&" */
static bool is_copy_assignment(Function f, Class c)
{
    if (f.parameters().size() != 1)
        return false;
    Type type = (*f.parameters().begin()).type;
    if (auto reference = type.as_reference()) {
        if (!reference->is_lvalue())
            return false;
        type = reference->referred();
    }
    auto of = type.as_class();
    return of && *of == c;
}

/*
 * [abi:class-types] "POD for the purpose of layout": C++03's POD, an
 * aggregate of no base class, no virtual function, no private or
 * protected non-static data member, no user-declared constructor, copy
 * assignment or destructor ([impl.clang]: one user-provided), no default
 * member initializer (the members' part comes as they are placed); Apple's
 * is known once the class is complete (Class::keep_tail_padding)
 */
ClassLayout::ClassLayout(Context &context, Class c)
    : context(context), c(c), union_(c.key() == ClassKey::Union),
      pod(!context.apple_layout() && c.bases().empty() && !c.is_dynamic() &&
          !c.has_default_member_initializer() &&
          (c.data_member_access() &
           ~static_cast<uint8_t>(MemberAccess::Public)) == 0)
{
    Name assign = Name::operator_of(PreprocessingOpOrPunc::Equal);
    for (Declaration d : c.members()) {
        /* (a constructor template: any, a copy assignment is none) */
        if (auto t = d.as_template();
            t && t->pattern() && t->pattern()->as_function() &&
            t->pattern()->as_function()->is_constructor())
            pod = pod && t->pattern()->as_function()->is_deleted();
        auto f = d.as_function();
        if (!f || !user_provided(*f))
            continue;
        if (f->is_constructor() || f->name().is_destructor() ||
            (f->name() == assign && is_copy_assignment(*f, c)))
            pod = false;
    }
    /* [dcl.align]/5: the strictest of its alignment-specifiers and what its
       subobjects need */
    if (uint32_t asked = c.symbol_attributes().alignment)
        alignment = asked;
}

/*
 * [abi:class-types] I to IV: the virtual table pointer, or the primary
 * base; the other non-virtual bases and the data members in declaration
 * order (II), which are what the class takes as a base class subobject;
 * the virtual bases (III); then sizeof(C), align(C) and dsize(C).  Ported
 * from abi/itanium/layout.cpp.
 */
void ClassLayout::run()
{
    largest = largest_empty_subobject();
    place_vptr();
    bool placed = place_bases() && place_members();
    nonvirtual_size = std::max(size, data_bytes());
    nonvirtual_alignment = alignment;
    if (placed && !too_many)
        placed = place_virtual_bases();
    if (too_many)
        context.not_yet(c.where(), "class.mem",
                        "the layout of a class of this many empty subobjects");
    else if (placed)
        finalize();
}

/* "If C is a dynamic class type: ... If C has no primary base class,
   allocate the virtual table pointer for C at offset zero, and set
   sizeof(C), align(C), and dsize(C) to the appropriate values for a
   pointer" */
void ClassLayout::place_vptr()
{
    if (!c.is_dynamic() || c.primary_base())
        return;
    ObjectLayout pointer = context.pointer_layout();
    data_bits = pointer.size * 8;
    size = pointer.size;
    /* [impl.clang]: a packed class's is 1, and #pragma pack caps it too */
    if (c.symbol_attributes().packed)
        pointer.alignment = 1;
    align_to(limited(pointer.alignment));
}

/* II: the primary base first, at offset 0 */
bool ClassLayout::place_bases()
{
    find_indirect_primaries(c, none_value, none_value, 0);
    auto primary = c.primary_base();
    if (primary && c.primary_base_is_virtual()) {
        if (!place_sharing(*c.virtual_base(*primary)))
            return false;
    }
    if (primary && !c.primary_base_is_virtual())
        for (BaseClass base : c.bases())
            if (Declaration(base.base) == Declaration(*primary) &&
                !place_sharing(base))
                return false;
    /* (stops at the first the model does not lay out) */
    bool laid_out = true;
    for (BaseClass base : c.bases()) {
        bool first = primary && !c.primary_base_is_virtual() &&
                     Declaration(base.base) == Declaration(*primary);
        if (!base.virtual_ && !first)
            laid_out = laid_out && place_sharing(base);
    }
    return laid_out;
}

bool ClassLayout::is_placed(Class v) const
{
    bool found = false;
    for (const Class &each : placed_bases)
        found = found || Declaration(each) == Declaration(v);
    return found;
}

/* the first base class subobject that has a virtual base as its primary
   base, depth first in declaration order, shares its place (clang's and
   GCC's choice when several do) */
void ClassLayout::find_indirect_primaries(Class of, Optional<Class> anchor,
                                          Optional<Class> direct,
                                          uint64_t offset)
{
    auto primary = of.primary_base();
    if (primary && of.primary_base_is_virtual()) {
        bool claimed = false;
        for (const IndirectPrimary &known : primaries)
            claimed = claimed || Declaration(known.of) == Declaration(*primary);
        if (!claimed)
            primaries.append({.of = *primary,
                              .anchor = anchor,
                              .direct = direct,
                              .offset = offset});
    }
    for (BaseClass base : of.bases()) {
        if (!base.virtual_) {
            find_indirect_primaries(base.base, anchor,
                                    direct.value_or(base.base),
                                    offset + base.offset);
            continue;
        }
        bool seen = false;
        for (const Class &each : visited)
            seen = seen || Declaration(each) == Declaration(base.base);
        if (seen)
            continue;
        visited.append(base.base);
        find_indirect_primaries(base.base, base.base, base.base, 0);
    }
}

void ClassLayout::place_with(Class v, uint64_t at)
{
    placed_bases.append(v);
    for (const IndirectPrimary &inner : primaries) {
        if (!inner.anchor || Declaration(*inner.anchor) != Declaration(v) ||
            is_placed(inner.of))
            continue;
        c.virtual_base(inner.of)->place(context, at + inner.offset);
        place_with(inner.of, at + inner.offset);
    }
}

void ClassLayout::gather_shared(Class v, uint64_t at)
{
    for (const IndirectPrimary &inner : primaries) {
        if (!inner.anchor || Declaration(*inner.anchor) != Declaration(v))
            continue;
        shared_primaries.append(
            {.type = inner.of, .offset = at + inner.offset});
        gather_shared(inner.of, at + inner.offset);
    }
}

/* `base` with the virtual bases that share its place: those that are the
   primary base of a subobject in it */
bool ClassLayout::place_sharing(BaseClass base)
{
    shared_primaries.clear();
    if (!base.virtual_)
        for (const IndirectPrimary &inner : primaries) {
            if (inner.anchor || !inner.direct ||
                Declaration(*inner.direct) != Declaration(base.base))
                continue;
            shared_primaries.append({.type = inner.of, .offset = inner.offset});
            gather_shared(inner.of, inner.offset);
        }
    else
        gather_shared(base.base, 0);
    bool laid_out = place_base(base);
    shared_primaries.clear();
    return laid_out;
}

/* [abi:class-types] III: each virtual base class, direct or indirect,
   depth first in declaration order, as a non-virtual base is (II), except
   those that are a primary base: allocated with the subobject they are
   the primary base of */
bool ClassLayout::place_virtual_bases()
{
    if (!c.has_virtual_bases())
        return true;
    /* (the bases have their offsets now) */
    primaries.clear();
    visited.clear();
    find_indirect_primaries(c, none_value, none_value, 0);
    for (BaseClass base : c.virtual_bases()) {
        if (is_placed(base.base))
            continue;
        Optional<IndirectPrimary> claimed;
        for (const IndirectPrimary &known : primaries)
            if (Declaration(known.of) == Declaration(base.base))
                claimed = known;
        if (claimed && !claimed->anchor) {
            base.place(context, claimed->offset);
            place_with(base.base, claimed->offset);
            continue;
        }
        /* (with its virtual base, when that one is placed) */
        if (claimed)
            continue;
        if (!place_sharing(base))
            return false;
        place_with(base.base, c.virtual_base(base.base)->offset);
    }
    /* (one whose subobject was never placed: as any virtual base) */
    bool laid_out = true;
    for (BaseClass base : c.virtual_bases()) {
        if (is_placed(base.base))
            continue;
        laid_out = laid_out && place_base(base);
        if (laid_out)
            place_with(base.base, c.virtual_base(base.base)->offset);
    }
    return laid_out;
}

/* "If D is not an empty base class ...: Start at offset dsize(C),
   incremented if necessary for alignment to nvalign(D) ... Place D at
   this offset unless doing so would result in two components (direct or
   indirect) of the same type having the same offset"; "If D is an empty
   proper base class ...: First, attempt to place D at offset zero.  If
   unsuccessful (due to a component type conflict), proceed with attempts
   at dsize(C) as for non-empty bases" */
bool ClassLayout::place_base(BaseClass base)
{
    Class type = base.base;
    /* (a base the model did not lay out leaves this one unlaid too) */
    if (type.alignment() == 0)
        return false;
    uint32_t nvalign = limited(type.nonvirtual_alignment());
    align_to(nvalign);
    uint64_t start = valign_up(data_bytes(), nvalign);
    bool at_start = type.is_empty() && !conflicts(type, 0, false);
    for (const Shared &with : shared_primaries)
        at_start = at_start && !conflicts(with.type, with.offset, false);
    if (at_start)
        start = 0;
    uint64_t offset = free_offset(type, start, nvalign, 1, 0, false);
    for (uint32_t i = 0; i < shared_primaries.size(); i++) {
        Shared with = shared_primaries[i];
        while (conflicts(with.type, offset + with.offset, false) ||
               conflicts(type, offset, false)) {
            offset += nvalign;
            i = 0;
            with = shared_primaries[0];
        }
    }
    record_empty(type, offset, false, type.is_empty());
    for (const Shared &with : shared_primaries)
        record_empty(with.type, offset + with.offset, false, false);
    /* [impl.clang]: #pragma pack does not lower what an empty base at
       offset zero aligns the class to */
    if (at_start && offset == 0)
        align_to(type.nonvirtual_alignment());
    base.place(context, offset);
    if (type.is_empty()) {
        size = std::max(size, offset + type.size());
        return true;
    }
    /* "update sizeof(C) to max (sizeof(C), offset(D)+nvsize(D))", "update
       dsize(C) to offset(D)+nvsize(D)" */
    data_bits = (offset + type.nonvirtual_size()) * 8;
    size = std::max(size, offset + type.nonvirtual_size());
    return true;
}

bool ClassLayout::place_members()
{
    auto unnamed = c.first_unnamed_bit_field();
    bool placed = true;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        placed = placed && place_unnamed(unnamed, *member);
        placed = placed && place_member(*member);
    }
    return placed && place_unnamed(unnamed, none_value);
}

/* the unnamed bit-fields written before `member` (all that are left, given
   none) */
bool ClassLayout::place_unnamed(Optional<UnnamedBitFieldIndex> &cursor,
                                Optional<DataMember> member)
{
    while (cursor) {
        auto at = cursor;
        UnnamedBitField field = c.next_unnamed_bit_field(at);
        if (member && member->index().precedes(field.before))
            break;
        auto placed = *cursor;
        cursor = at;
        auto natural = context.layout(field.type);
        if (!natural)
            return false;
        uint64_t start =
            place_bits({.natural = *natural,
                        .asked = field.alignment,
                        .width = field.width,
                        .packed = c.symbol_attributes().packed || field.packed,
                        .named = false});
        c.place_unnamed_bit_field(context, placed, start);
    }
    return true;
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
   no POD for layout and not packed itself (Apple's does) */
ObjectLayout ClassLayout::member_layout_of(const Context &context,
                                           Class of_class, DataMember member,
                                           ObjectLayout natural)
{
    ObjectLayout layout = natural;
    SymbolAttributes asked = member.symbol_attributes();
    /* [ext:gnu_attributes] the type's alignment is that of the typedef-name
       it was written as, which packed and aligned change */
    if (asked.alias_alignment)
        layout.alignment = asked.alias_alignment;
    bool packed = asked.packed;
    if (of_class.symbol_attributes().packed) {
        auto of = member.type().as_class();
        packed = packed || !of || context.apple_layout() ||
                 of->is_pod_for_layout() || of->symbol_attributes().packed;
    }
    if (packed)
        layout.alignment = 1;
    layout.alignment = std::max(layout.alignment, asked.alignment);
    if (uint32_t limit = of_class.symbol_attributes().alignment_limit)
        layout.alignment = std::min(layout.alignment, limit);
    return layout;
}

bool ClassLayout::place_member(DataMember member)
{
    auto natural = context.member_object_layout(member.type());
    if (!natural)
        return false;
    pod = pod && member.is_pod_for_layout();
    if (member.bit_width()) {
        place_bit_field(member, *natural);
        return true;
    }
    ObjectLayout layout = member_layout(member, *natural);
    align_to(layout.alignment);
    if (member.is_overlapping()) {
        place_overlapping(member, layout);
        return true;
    }
    uint64_t offset = 0;
    auto elements = class_elements(member.type());
    if (!union_) {
        offset = valign_up(data_bytes(), layout.alignment);
        if (elements)
            offset = free_offset(elements->type, offset, layout.alignment,
                                 elements->count, elements->type.size(), true);
    }
    /* (a member's empty subobjects matter to the members that may share
       an offset with them, and to the virtual bases, which are placed later:
       each other one begins past its end) */
    if (elements && (c.has_overlapping_members() || c.has_virtual_bases()))
        record_empty(
            elements->type, offset, true, false,
            {.count = elements->count, .stride = elements->type.size()});
    member.place(context, offset);
    data_bits = std::max(data_bits, (offset + layout.size) * 8);
    size = std::max(size, offset + layout.size);
    return true;
}

/* "If D is a potentially-overlapping data member of class type ...": an
   empty one at offset 0 or, on a component type conflict, from dsize(C) on,
   as an empty base; another from dsize(C) on, which it raises by its own
   dsize alone (a union's all at 0) */
void ClassLayout::place_overlapping(DataMember member, ObjectLayout layout)
{
    Class type = *member.type().as_class();
    uint64_t offset = 0;
    if (!union_) {
        offset = valign_up(data_bytes(), layout.alignment);
        if (type.is_empty() && !conflicts(type, 0, true))
            offset = 0;
        offset = free_offset(type, offset, layout.alignment, 1, 0, true);
    }
    record_empty(type, offset, true, true);
    member.place(context, offset);
    if (type.is_empty()) {
        size = std::max(size, offset + layout.size);
        /* [impl.clang]: a bit-field after it begins a byte */
        data_bits = data_bytes() * 8;
        return;
    }
    /* ([impl.clang]: what is past an empty subobject that raised the size,
       whatever the data size is) */
    uint64_t own = type.nonvirtual_size();
    for (BaseClass base : type.virtual_bases())
        if (!base.base.is_empty())
            own = std::max(own, base.offset + base.base.nonvirtual_size());
    data_bits = std::max(data_bits, (offset + own) * 8);
    size = std::max(size, data_bytes());
    padded_size = std::max(padded_size, offset + layout.size);
}

/* "the bit-field is allocated as required by the base C ABI": "at the
   next available bit" when it fits in a unit of its type's size aligned
   to it, else at the next such unit; one of width zero ends the unit.  [ext:gnu_attributes],
   [impl.clang]: a packed one at the next bit, whatever unit it ends in;
   aligned(N) moves one that fits; under #pragma pack there is no padding
   but for an N within its limit, and packed changes nothing of what the
   class is aligned to.  An unnamed one aligns the class on AAPCS64 alone.
   The bit it begins at */
uint64_t ClassLayout::place_bits(const BitField &field)
{
    uint64_t unit = field.natural.size * 8;
    if (field.width > unit)
        return place_wide_bits(field.width);
    uint32_t asked = field.asked;
    uint32_t limit = c.symbol_attributes().alignment_limit;
    uint64_t of_bits = 1;
    uint32_t of_class = 1;
    if (!field.packed || !field.width) {
        of_bits = uint64_t{field.natural.alignment} * 8;
        of_class = field.natural.alignment;
    }
    if (limit && field.width)
        of_class = std::min(std::max(field.natural.alignment, asked), limit);
    if (field.named || context.unnamed_bit_fields_align())
        align_to(std::max(of_class, limited(asked)));
    of_bits = std::max(of_bits, uint64_t{asked} * 8);
    uint64_t start = 0;
    if (!union_)
        start = data_bits;
    if (!field.width || (!limit && start % of_bits + field.width > unit))
        start = valign_up(start, of_bits);
    else if (asked && (!limit || asked <= limit))
        start = valign_up(start, uint64_t{asked} * 8);
    data_bits = std::max(data_bits, start + field.width);
    size = std::max(size, data_bytes());
    return start;
}

/* "If sizeof(T)*8 < n, let T' be the largest integral POD type with
   sizeof(T')*8 <= n.  The bit-field is allocated starting at the next
   offset aligned appropriately for T', with length n bits."  [impl.clang]:
   T' an unsigned standard integer type (AArch64: or unsigned __int128), the
   class aligned to it whatever packs it, and no bit of the last byte before
   it is used */
uint64_t ClassLayout::place_wide_bits(uint32_t width)
{
    uint32_t needed = 1;
    for (FundamentalType unit :
         {FundamentalType::UnsignedShortInt, FundamentalType::UnsignedInt,
          FundamentalType::UnsignedLongInt,
          FundamentalType::UnsignedLongLongInt}) {
        auto natural = context.layout(Type::fundamental(unit));
        if (natural->size * 8 <= width)
            needed = natural->alignment;
    }
    if (width >= 128 && !context.is_x86_64() && !context.is_wasm())
        needed = 16;
    uint64_t start = 0;
    if (!union_)
        start = valign_up(data_bytes() * 8, uint64_t{needed} * 8);
    data_bits = std::max(data_bits, start + width);
    size = std::max(size, data_bytes());
    align_to(needed);
    return start;
}

void ClassLayout::place_bit_field(DataMember member, ObjectLayout natural)
{
    if (uint32_t alias = member.symbol_attributes().alias_alignment)
        natural.alignment = alias;
    uint64_t start = place_bits({.natural = natural,
                                 .asked = member.symbol_attributes().alignment,
                                 .width = member.declared_bit_width(),
                                 .packed = c.symbol_attributes().packed ||
                                           member.symbol_attributes().packed,
                                 .named = true});
    /* (a _BitInt's of more than 128 bits begin in one of its words) */
    uint64_t unit = natural.size * 8;
    if (is_big_integer(member.type().representation()))
        unit = 64;
    if (member.is_packed_bit_field())
        unit = 8;
    uint64_t unit_start = start / unit * unit;
    member.place_bit_field(context, unit_start / 8,
                           static_cast<uint8_t>(start - unit_start));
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
    /* (an empty base raises sizeof(C) and leaves dsize(C) where it was) */
    uint64_t covered = std::max(size, data_bytes());
    uint64_t total = valign_up(std::max(covered, padded_size), alignment);
    /* [ext:gnu_zero_length_array] [impl.clang]: a class of no bytes that
       is not empty (its members are arrays of no elements, or of such
       classes) stays of no bytes */
    if (!total && c.is_empty())
        total = alignment;
    uint64_t data_size = data_bytes();
    if (c.is_empty())
        largest = static_cast<uint32_t>(total);
    if (pod) {
        data_size = total;
        covered = total;
    }
    if (!c.has_virtual_bases())
        nonvirtual_size = covered;
    c.record_layout(context, {.size = total,
                              .alignment = alignment,
                              .natural_alignment = natural_alignment,
                              .data_size = data_size,
                              .pod_for_layout = pod,
                              .largest_empty = largest,
                              .nonvirtual_size = nonvirtual_size,
                              .nonvirtual_alignment = nonvirtual_alignment});
}

uint64_t ClassLayout::free_offset(Class type, uint64_t start, uint64_t step,
                                  uint64_t count, uint64_t stride,
                                  bool complete)
{
    if (!type.holds_empty() || empty.empty())
        return start;
    /* (each element of an array is a component too; past `last`, none
       conflicts) */
    uint64_t offset = start;
    for (;;) {
        bool clash = false;
        for (uint64_t i = 0; i < count && offset + i * stride <= last && !clash;
             i++)
            clash = conflicts(type, offset + i * stride, complete);
        if (!clash)
            return offset;
        offset += step;
    }
}

bool ClassLayout::is_at(const EmptySubobject &placed, uint64_t at)
{
    if (at < placed.offset)
        return false;
    uint64_t past = at - placed.offset;
    if (placed.count == 1 || placed.stride == 0)
        return past == 0;
    return past % placed.stride == 0 && past / placed.stride < placed.count;
}

/* a component of class `type` at `at` would put an empty subobject where
   one of the same type already is (its own bases' and members' included, and
   a complete object's virtual bases') */
bool ClassLayout::conflicts(Class type, uint64_t at, bool complete) const
{
    /* (nothing recorded past `last`: no conflict there) */
    if (at > last || !type.holds_empty())
        return false;
    bool clash = false;
    if (type.is_empty())
        for (const EmptySubobject &placed : empty)
            clash = clash || (Declaration(placed.type) == Declaration(type) &&
                              is_at(placed, at));
    if (clash)
        return true;
    for (BaseClass base : type.bases())
        clash = clash || (!base.virtual_ && base.base.holds_empty() &&
                          conflicts(base.base, at + base.offset, false));
    if (complete)
        for (BaseClass base : type.virtual_bases())
            clash = clash || (base.base.holds_empty() &&
                              conflicts(base.base, at + base.offset, false));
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
             i < elements->count &&
             at + member->offset() + i * elements->type.size() <= last;
             i++)
            if (conflicts(elements->type,
                          at + member->offset() + i * elements->type.size(),
                          true))
                return true;
    }
    return false;
}

uint32_t ClassLayout::largest_empty_subobject() const
{
    uint32_t found = 0;
    for (BaseClass base : c.bases())
        found = std::max(found, base.base.largest_empty());
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            if (auto elements = class_elements(member->type()))
                found = std::max(found, elements->type.largest_empty());
    return found;
}

/* the empty subobjects of a component of class `type` at `at`, or of each of
   those `repeated` from there on */
void ClassLayout::record_empty(Class type, uint64_t at, bool complete,
                               bool anywhere, Repeated repeated)
{
    if (!type.holds_empty() || !repeated.count || too_many ||
        (!anywhere && at >= largest))
        return;
    if (!anywhere && repeated.stride)
        repeated.count =
            std::min(repeated.count, (largest - at - 1) / repeated.stride + 1);
    if (type.is_empty()) {
        if (empty.size() >= empty_limit) {
            too_many = true;
            return;
        }
        empty.append({.type = type,
                      .offset = at,
                      .count = repeated.count,
                      .stride = repeated.stride});
        last = std::max(last, at + (repeated.count - 1) * repeated.stride);
    }
    for (BaseClass base : type.bases())
        if (!base.virtual_ && base.base.holds_empty())
            record_empty(base.base, at + base.offset, false, anywhere,
                         repeated);
    if (complete)
        for (BaseClass base : type.virtual_bases())
            if (base.base.holds_empty())
                record_empty(base.base, at + base.offset, false, anywhere,
                             repeated);
    for (Declaration d : type.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        auto elements = class_elements(member->type());
        if (!elements || !elements->type.holds_empty())
            continue;
        Repeated inner = {.count = elements->count,
                          .stride = elements->type.size()};
        uint64_t begin = at + member->offset();
        if (repeated.count == 1) {
            record_empty(elements->type, begin, true, anywhere, inner);
            continue;
        }
        /* (an array in an array's elements: the shorter one written out) */
        Repeated outer = repeated;
        if (outer.count < inner.count)
            std::swap(outer, inner);
        for (uint64_t i = 0; i < inner.count && !too_many; i++)
            record_empty(elements->type, begin + i * inner.stride, true,
                         anywhere, outer);
    }
}

/* [impl.clang]: the x86-64 psABI, 3.1.2: "an array uses the same alignment as its
   elements, except that a local or global array variable of length at least
   16 bytes ... always has alignment of at least 16 bytes"; [impl.clang]: a
   declaration that asks for an alignment has that one, and Microsoft's
   compiler does not do it; clang does for WebAssembly */
Optional<uint64_t> Variable::object_alignment(const Context &context) const
{
    Type type = this->type();
    auto layout = context.layout(type);
    if (!layout)
        return none_value;
    SymbolAttributes asked = symbol_attributes();
    uint64_t alignment = std::max<uint64_t>(asked.alignment, layout->alignment);
    if (!asked.alignment && (context.is_x86_64() || context.is_wasm()) &&
        !context.microsoft_layout() && type.as_array() && layout->size >= 16)
        alignment = std::max<uint64_t>(alignment, 16);
    return alignment;
}

} // namespace cplusplus::sema2

} // extern "C++"
