/*
 * vtable-layout.cpp: the components of virtual tables and VTTs
 * (vtable-layout.h).
 */
module;

#include <ranges>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

static bool same(Class a, Class b)
{
    return Declaration(a) == Declaration(b);
}

/* `c` is not in `seen`, where it is put */
static bool first_time(OwnedArray<Class> &seen, Class c)
{
    for (const Class &each : seen)
        if (same(each, c))
            return false;
    seen.append(c);
    return true;
}

/* the offset of the virtual base `v` in a complete object of `of` */
static uint64_t virtual_offset(Class of, Class v)
{
    if (same(of, v))
        return 0;
    return of.virtual_base(v)->offset;
}

/*
 * [abi:vtable-components]: the vbase offsets of a class's virtual table,
 * and in a virtual base's own table the vcall offsets of its functions, in
 * the order they are added: nearest the address point first, so the entry
 * added i-th is 3 + i pointers before it (past the typeinfo pointer and
 * the offset to top), a pointer `word` bytes.
 */
namespace
{
class OffsetEntries
{
  public:
    /* `overriders`: the most derived class, whose final overriders the
       vcall offsets are for (none: only where each entry is matters) */
    OffsetEntries(Class layout, Optional<Class> overriders, uint32_t word)
        : layout(layout), overriders(overriders), word(word)
    {
    }
    void add(const SubobjectPlace &base, bool is_virtual, int64_t location,
             int64_t start);

    struct Vcall {
        VirtualMember member;
        int64_t entry = 0;
    };
    struct Vbase {
        Class of;
        int64_t entry = 0;
    };
    OwnedArray<int64_t> values;
    OwnedArray<Vcall> vcalls;
    OwnedArray<Vbase> vbases;

  private:
    int64_t next_entry() const
    {
        return -int64_t{word} * (3 + static_cast<int64_t>(values.size()));
    }
    void add_vbases(Class of, int64_t location);
    void add_vcalls(const SubobjectPlace &base, int64_t location,
                    int64_t start);

    Class layout;
    Optional<Class> overriders;
    uint32_t word;
    OwnedArray<Class> visited;
};
} // namespace

/* (`location`: where the table's subobject is in an object of `layout`;
   `start`: where the most derived object is) */
void OffsetEntries::add(const SubobjectPlace &base, bool is_virtual,
                        int64_t location, int64_t start)
{
    /* the primary base's own come first, its vcall offsets only when it is
       a virtual base */
    if (auto primary = primary_place(base))
        add(*primary, base.of.primary_base_is_virtual(), location, start);
    add_vbases(base.of, location);
    if (is_virtual)
        add_vcalls(base, location, start);
}

void OffsetEntries::add_vbases(Class of, int64_t location)
{
    for (BaseClass base : of.bases()) {
        if (base.virtual_ && first_time(visited, base.base)) {
            vbases.append({.of = base.base, .entry = next_entry()});
            values.append(
                static_cast<int64_t>(virtual_offset(layout, base.base)) -
                location);
        }
        add_vbases(base.base, location);
    }
}

void OffsetEntries::add_vcalls(const SubobjectPlace &base, int64_t location,
                               int64_t start)
{
    auto primary = base.of.primary_base();
    bool virtual_primary = base.of.primary_base_is_virtual();
    if (primary && !virtual_primary)
        add_vcalls(*primary_place(base), location, start);
    OwnedArray<VirtualMember> members;
    virtual_members(base, members);
    for (const VirtualMember &member : members) {
        bool repeated = false;
        for (const Vcall &earlier : vcalls) {
            bool both = earlier.member.function && member.function;
            repeated = repeated ||
                       (earlier.member.destructor && member.destructor) ||
                       (both && same_virtual_signature(*earlier.member.function,
                                                       *member.function));
        }
        if (repeated)
            continue;
        vcalls.append({.member = member, .entry = next_entry()});
        int64_t offset = 0;
        if (overriders) {
            SubobjectPlace at = final_overrider(*overriders, member).at;
            auto place = static_cast<int64_t>(at.within);
            if (at.in)
                place += static_cast<int64_t>(virtual_offset(layout, *at.in));
            else
                place += start;
            offset = place - location;
        }
        values.append(offset);
    }
    for (BaseClass inner : base.of.bases()) {
        bool is_primary =
            primary && !virtual_primary && same(*primary, inner.base);
        if (!inner.virtual_ && !is_primary)
            add_vcalls(base_place(base, inner), location, start);
    }
}

int64_t vbase_entry(Class of, Class base, uint32_t word)
{
    OffsetEntries entries(of, none_value, word);
    entries.add({.of = of, .in = none_value, .within = 0}, false, 0, 0);
    for (const OffsetEntries::Vbase &each : entries.vbases)
        if (same(each.of, base))
            return each.entry;
    VBUG("a virtual base without an offset in the virtual table");
}

/* where the virtual table of the virtual base `base` holds the vcall
   offset of `member` */
static int64_t vcall_entry(Class base, const VirtualMember &member,
                           uint32_t word)
{
    OffsetEntries entries(base, none_value, word);
    entries.add({.of = base, .in = none_value, .within = 0}, true, 0, 0);
    for (const OffsetEntries::Vcall &each : entries.vcalls) {
        if (each.member.destructor && member.destructor)
            return each.entry;
        if (each.member.function && member.function &&
            same_virtual_signature(*each.member.function, *member.function))
            return each.entry;
    }
    VBUG("a virtual function without a vcall offset");
}

/* ---- the virtual table group ---- */

VtableLayout::VtableLayout(const VtableRequest &asked) : asked(asked)
{
    SubobjectPlace whole{.of = asked.of, .in = none_value, .within = 0};
    primary_and_secondary(whole, false, asked.is_virtual);
    find_primary_virtual_bases(whole);
    visited.clear();
    virtual_base_tables(asked.of);
}

uint32_t VtableLayout::address_point(Class of, uint64_t offset) const
{
    for (const AddressPoint &point : points)
        if (point.offset == offset && same(point.of, of))
            return point.index;
    VBUG("a base class subobject without a virtual table");
}

/* where a subobject of the class laid out is in an object of `within` */
int64_t VtableLayout::offset_of(const SubobjectPlace &place) const
{
    uint64_t start = asked.at;
    if (place.in)
        start = virtual_offset(asked.within, *place.in);
    return static_cast<int64_t>(start + place.within);
}

/* the virtual table whose pointer the subobject `base` holds, its primary
   bases' too, and those of its other bases ([abi:vtable-components]:
   vcall and vbase offsets, offset to top, typeinfo pointer, functions).
   `virtually`: along a path with a virtual base */
void VtableLayout::primary_and_secondary(const SubobjectPlace &base,
                                         bool virtually, bool is_virtual)
{
    int64_t location = offset_of(base);
    auto start = static_cast<int64_t>(asked.at);
    OffsetEntries entries(asked.within, asked.of, asked.word);
    entries.add(base, is_virtual, location, start);
    for (int64_t value : std::views::reverse(entries.values))
        components.append(
            {.kind = VtableComponent::Kind::Offset, .offset = value});
    components.append(
        {.kind = VtableComponent::Kind::Offset, .offset = start - location});
    components.append({.kind = VtableComponent::Kind::Typeinfo});
    uint32_t point = components.size();
    functions(base);
    /* each class along the chain of primary bases shares the pointer (a
       virtual one only when it is there in the object laid out) */
    for (Optional<SubobjectPlace> each = base; each;
         each = primary_place(*each)) {
        if (offset_of(*each) != location)
            break;
        points.append({.of = each->of,
                       .offset = static_cast<uint64_t>(location),
                       .index = point});
    }
    secondary(base, virtually);
}

void VtableLayout::secondary(const SubobjectPlace &base, bool virtually)
{
    auto primary = base.of.primary_base();
    for (BaseClass inner : base.of.bases()) {
        if (inner.virtual_ || !inner.base.is_dynamic())
            continue;
        /* [abi:vtable-ctor-entries]: a base without virtual bases on no
           virtual path needs no construction virtual table */
        if (asked.construction() && !virtually &&
            !inner.base.has_virtual_bases())
            continue;
        SubobjectPlace place = base_place(base, inner);
        if (primary && !base.of.primary_base_is_virtual() &&
            same(*primary, inner.base))
            secondary(place, virtually);
        else
            primary_and_secondary(place, virtually, false);
    }
}

/* which function each slot of the table of `base` is for: the primary
   bases' first, each replaced by the class's that shares its slot */
void VtableLayout::occupy(const SubobjectPlace &base,
                          OwnedArray<Occupant> &slots)
{
    if (auto primary = primary_place(base))
        occupy(*primary, slots);
    OwnedArray<VirtualMember> members;
    virtual_members(base, members);
    for (const VirtualMember &member : members) {
        Occupant &slot = slots[member.slot];
        Thunk through;
        if (slot.given && !asked.construction()) {
            VirtualMember chosen = final_overrider(asked.of, member);
            through = this_adjustment(slot.member, chosen);
            if (!through.this_entry || !same(chosen.at.of, asked.of))
                through = {};
            else
                add_beside(chosen, through);
        }
        slot = {.given = true, .member = member, .through_primary = through};
    }
}

void VtableLayout::add_beside(const VirtualMember &chosen, const Thunk &thunk)
{
    VtableComponent entry{.kind = VtableComponent::Kind::Function,
                          .offset = 0,
                          .function = chosen.function,
                          .of = chosen.at.of,
                          .thunk = thunk};
    if (chosen.destructor) {
        entry.kind = VtableComponent::Kind::CompleteDestructor;
        beside.append(entry);
        entry.kind = VtableComponent::Kind::DeletingDestructor;
    }
    beside.append(entry);
}

void VtableLayout::functions(const SubobjectPlace &base)
{
    using Kind = VtableComponent::Kind;
    OwnedArray<Occupant> slots;
    for (uint32_t i = 0; i < base.of.vtable_functions(); i++)
        slots.append({.given = false,
                      .member = {.function = none_value,
                                 .destructor = false,
                                 .slot = i,
                                 .at = base},
                      .through_primary = {}});
    occupy(base, slots);
    for (uint32_t i = 0; i < slots.size(); i++) {
        const Occupant &slot = slots[i];
        if (!slot.given) {
            components.append({.kind = Kind::Unused});
            continue;
        }
        VirtualMember chosen = final_overrider(asked.of, slot.member);
        /* [impl.clang]: the slot of an immediate function, which nothing
           calls through the table, holds a null pointer */
        if (chosen.function &&
            chosen.function->constexpr_kind() == ConstexprKind::Consteval) {
            components.append({.kind = Kind::Unused});
            if (slot.member.destructor) {
                components.append({.kind = Kind::Unused});
                i++;
            }
            continue;
        }
        if (!is_used(chosen, slot.member.at, base)) {
            components.append({.kind = Kind::Unused});
            if (slot.member.destructor) {
                components.append({.kind = Kind::Unused});
                i++;
            }
            continue;
        }
        Thunk thunk = slot.through_primary;
        bool pure = chosen.function && chosen.function->is_pure();
        if (chosen.function && slot.member.function &&
            !slot.member.destructor && !pure) {
            ReturnAdjustment result =
                return_adjustment(*chosen.function, *slot.member.function);
            if (result.needed)
                thunk.result_constant =
                    static_cast<int64_t>(result.found.first_offset);
            if (result.found.virtual_base)
                for (BaseClass shared : result.from->virtual_bases())
                    if (Declaration(shared.base).index() ==
                        *result.found.virtual_base)
                        thunk.result_entry =
                            vbase_entry(*result.from, shared.base, asked.word);
        }
        /* [impl.clang]: a thunk for the result adjusts `this` too, as
           GCC's does, where it need not */
        if (offset_of(slot.member.at) != offset_of(chosen.at) ||
            thunk.adjusts_result()) {
            Thunk moved = this_adjustment(slot.member, chosen);
            if (moved.adjusts_this()) {
                thunk.this_constant = moved.this_constant;
                thunk.this_entry = moved.this_entry;
            }
        }
        VtableComponent entry{.kind = Kind::Function,
                              .offset = 0,
                              .function = chosen.function,
                              .of = chosen.at.of,
                              .thunk = thunk};
        if (slot.member.destructor) {
            entry.kind = Kind::CompleteDestructor;
            components.append(entry);
            entry.kind = Kind::DeletingDestructor;
            i++;
        }
        components.append(entry);
    }
}

/* [impl.clang]: a function of a virtual primary base that is elsewhere in
   the object laid out is called through this table only when the table's
   own classes override it */
bool VtableLayout::is_used(const VirtualMember &chosen,
                           const SubobjectPlace &holder,
                           const SubobjectPlace &first) const
{
    if (offset_of(holder) == offset_of(first) || same(chosen.at.of, first.of))
        return true;
    for (Optional<SubobjectPlace> each = first; each;
         each = primary_place(*each)) {
        if (offset_of(*each) != offset_of(first))
            break;
        OwnedArray<VirtualMember> members;
        virtual_members(*each, members);
        for (const VirtualMember &member : members) {
            if (member.destructor && chosen.destructor)
                return true;
            if (member.function && chosen.function &&
                same_virtual_signature(*member.function, *chosen.function))
                return true;
        }
    }
    return false;
}

/* [abi:vtable-components]: from the subobject of the function called to
   the overrider's: across a virtual base, by that base's vcall offset;
   otherwise a constant.  A pure function's entry needs none */
Thunk VtableLayout::this_adjustment(const VirtualMember &overridden,
                                    const VirtualMember &chosen) const
{
    Thunk thunk;
    if (chosen.function && chosen.function->is_pure())
        return thunk;
    const SubobjectPlace &from = overridden.at;
    const SubobjectPlace &to = chosen.at;
    bool inside = !from.in || (to.in && same(*from.in, *to.in));
    if (inside) {
        thunk.this_constant =
            static_cast<int64_t>(to.within) - static_cast<int64_t>(from.within);
        return thunk;
    }
    thunk.this_constant = -static_cast<int64_t>(from.within);
    thunk.this_entry = vcall_entry(*from.in, overridden, asked.word);
    return thunk;
}

/* the virtual bases whose virtual table is that of the class they are the
   primary base of: they get no other */
void VtableLayout::find_primary_virtual_bases(const SubobjectPlace &base)
{
    auto primary = primary_place(base);
    if (primary && base.of.primary_base_is_virtual() &&
        (!asked.construction() || offset_of(*primary) == offset_of(base)))
        primary_virtual.append(primary->of);
    for (BaseClass inner : base.of.bases()) {
        if (inner.virtual_ && !first_time(visited, inner.base))
            continue;
        find_primary_virtual_bases(base_place(base, inner));
    }
}

void VtableLayout::virtual_base_tables(Class of)
{
    for (BaseClass base : of.bases()) {
        if (base.virtual_ && base.base.is_dynamic()) {
            bool primary = false;
            for (const Class &each : primary_virtual)
                primary = primary || same(each, base.base);
            if (!primary && first_time(visited, base.base))
                primary_and_secondary(
                    {.of = base.base, .in = base.base, .within = 0}, true,
                    true);
        }
        if (base.base.has_virtual_bases())
            virtual_base_tables(base.base);
    }
}

/* ---- the VTT ---- */

/* [abi:vtable-ctor-vtt]: the primary virtual pointer, the sub-VTTs of the
   non-virtual bases that have virtual bases, the secondary virtual
   pointers, and in the VTT of the class itself those of its virtual
   bases */
VttLayout::VttLayout(Class of, uint32_t word) : whole(of), word(word)
{
    vtt(of, 0, false);
}

void VttLayout::vtt(Class base, uint64_t offset, bool is_virtual)
{
    if (!base.has_virtual_bases())
        return;
    bool own = same(base, whole);
    if (!own)
        subs.append({.of = base, .offset = offset, .index = entries.size()});
    uint32_t table = tables.size();
    tables.append({.of = base,
                   .within = whole,
                   .word = word,
                   .at = offset,
                   .is_virtual = is_virtual});
    pointer(base, offset, table);
    for (BaseClass inner : base.bases())
        if (!inner.virtual_)
            vtt(inner.base, offset + inner.offset, false);
    OwnedArray<Class> seen;
    secondary_pointers(base, offset, false, table, seen);
    if (!own)
        return;
    seen.clear();
    virtual_vtts(base, seen);
}

void VttLayout::pointer(Class base, uint64_t offset, uint32_t table)
{
    entries.append(
        {.table = table, .point = {.of = base, .offset = offset, .index = 0}});
}

/* for each base that has virtual bases or is reached along a virtual path,
   but a non-virtual primary base, whose pointer is the class's own */
void VttLayout::secondary_pointers(Class base, uint64_t offset, bool virtually,
                                   uint32_t table, OwnedArray<Class> &seen)
{
    if (!base.has_virtual_bases() && !virtually)
        return;
    auto primary = base.primary_base();
    for (BaseClass inner : base.bases()) {
        if (!inner.base.is_dynamic())
            continue;
        bool inner_virtually = virtually || inner.virtual_;
        uint64_t at = offset + inner.offset;
        bool shares = false;
        if (inner.virtual_) {
            if (!first_time(seen, inner.base))
                continue;
            at = virtual_offset(whole, inner.base);
        } else {
            shares = primary && !base.primary_base_is_virtual() &&
                     same(*primary, inner.base);
        }
        if (!shares && (inner.base.has_virtual_bases() || inner_virtually)) {
            if (table == 0)
                secondaries.append(
                    {.of = inner.base, .offset = at, .index = entries.size()});
            pointer(inner.base, at, table);
        }
        secondary_pointers(inner.base, at, inner_virtually, table, seen);
    }
}

void VttLayout::virtual_vtts(Class base, OwnedArray<Class> &seen)
{
    for (BaseClass inner : base.bases()) {
        if (inner.virtual_) {
            if (!first_time(seen, inner.base))
                continue;
            vtt(inner.base, virtual_offset(whole, inner.base), true);
        }
        if (inner.base.has_virtual_bases())
            virtual_vtts(inner.base, seen);
    }
}

Optional<uint32_t> VttLayout::sub_vtt(Class base, uint64_t offset) const
{
    for (const SubVtt &sub : subs)
        if (sub.offset == offset && same(sub.of, base))
            return sub.index;
    return none_value;
}

Optional<uint32_t> VttLayout::secondary_pointer(Class base,
                                                uint64_t offset) const
{
    for (const Secondary &each : secondaries)
        if (each.offset == offset && same(each.of, base))
            return each.index;
    return none_value;
}

} // namespace cplusplus::sema

} // extern "C++"
