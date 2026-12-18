/* vtable-layout.cpp: the layout of virtual tables and VTTs (vtable-layout.h) */
#include "frontend/cplusplus/vtable-layout.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/* ---- virtual bases ([class.mi]/4) ---------------------------------- */

uint64_t VtableLayout::virtual_base_offset(sema::Class layout,
                                           sema::Class v) const
{
    return analysis.entity_table[analysis.virtual_base_of(layout, v).value()]
        .details()
        .offset;
}

uint32_t VtableLayout::group_count(const TableSpec &t) const
{
    uint32_t count = analysis.dynamic_of(t.k)->group_count;
    Optional<sema::Class> a = primary_virtual_class(t.k);
    if (t.construction && a &&
        virtual_base_offset(t.layout, a.value()) != t.base_offset)
        count++;
    return count;
}

VtableGroup VtableLayout::group(const TableSpec &t, uint32_t g) const
{
    Optional<const DynamicClass &> d = analysis.dynamic_of(t.k);
    if (g < d->group_count)
        return analysis.vtable_groups[d->first_group + g];
    /* the primary virtual base's functions, as k overrides them (the
       first slots of k's primary table) */
    sema::Class a = primary_virtual_class(t.k).value();
    VtableGroup lost = analysis.vtable_groups[d->first_group];
    lost.slot_count = analysis.dynamic_of(a)->slot_count;
    lost.subobject_class = a;
    lost.in_virtual_base = a;
    lost.virtual_primary = true;
    return lost;
}

int64_t VtableLayout::group_location(const TableSpec &t, uint32_t group) const
{
    const VtableGroup g = this->group(t, group);
    if (!g.in_virtual_base)
        return static_cast<int64_t>(g.offset);
    return static_cast<int64_t>(
               virtual_base_offset(t.layout, g.in_virtual_base.value()) +
               g.offset_in_virtual) -
           static_cast<int64_t>(t.base_offset);
}

/* [abi:vtable-ctor-entries]: "Some of the base class subobjects may not
   need construction virtual tables": [impl.clang] those of non-virtual
   bases without virtual bases */
bool VtableLayout::group_included(const TableSpec &t, uint32_t group) const
{
    if (!t.construction || !group)
        return true;
    const VtableGroup g = this->group(t, group);
    return g.in_virtual_base || g.subobject_class.value().has_virtual_bases();
}

/*
 * [abi:vtable-components]: a table's vbase offsets, one per virtual base
 * of the class whose primary table it is, "added to the derived class
 * object address (i.e. the address of its virtual table pointer) to get
 * the address of a virtual base class subobject", nearest the address
 * point first; then, in a virtual base's own table, its vcall offsets
 * ([abi:vtable-construction] category 3: one per virtual function of
 * the base's primary table and of its non-virtual bases' tables, the
 * first of a signature only), each the offset from the virtual base to
 * the subobject of the final overrider.  No class overrides a function
 * of a virtual base yet (dynamic_class_record), so that subobject is in
 * the virtual base.
 */
void VtableLayout::group_offsets(const TableSpec &t, uint32_t group,
                                 OwnedArray<int64_t> &out, bool &unknown) const
{
    const VtableGroup g = this->group(t, group);
    int64_t at = group_location(t, group);
    Optional<const DynamicClass &> sd =
        analysis.dynamic_of(g.subobject_class.value());
    /* [abi:vtable-components]: in the primary virtual table of a class
       whose primary base chain ends in a virtual base A, A's own entries
       (its vbase offsets, then its vcall offsets) are nearest the address
       point, "the vcall and vbase offsets added by the derived class all
       come before" them.  (A table of a virtual base whose own primary
       base is virtual is not laid out: unknown) */
    Optional<sema::Class> primary_virtual =
        primary_virtual_class(g.subobject_class.value());
    uint32_t shared = 0;
    if (primary_virtual)
        shared =
            analysis.dynamic_of(primary_virtual.value())->vbase_entry_count;
    auto primary_vcalls = [&]() {
        OwnedArray<VcallEntry> entries;
        vcall_functions(primary_virtual.value(), entries);
        for (const VcallEntry &e : entries) {
            if (e.group) {
                unknown = true;
                out.append(0);
                continue;
            }
            sema::Function f = analysis.vtable_slots[g.first_slot + e.slot];
            /* an override from another subobject of the complete object
               (ae::what of std::exception::what, ae a virtual base
               beside the primary one): found in k's other tables */
            if (f ==
                analysis.vtable_slots
                    [analysis.dynamic_of(primary_virtual.value())->first_slot +
                     e.slot]) {
                Optional<const DynamicClass &> kd = analysis.dynamic_of(t.k);
                for (uint32_t h = 0; h < kd->group_count; h++) {
                    const VtableGroup &kg =
                        analysis.vtable_groups[kd->first_group + h];
                    for (uint32_t m = 0; m < kg.slot_count; m++) {
                        sema::Function c =
                            analysis.vtable_slots[kg.first_slot + m];
                        if (c != f && analysis.overrides_function(c, f))
                            f = c;
                    }
                }
            }
            /* not overridden: the virtual base itself, which may be
               one of several subobjects of its class */
            if (f ==
                analysis.vtable_slots
                    [analysis.dynamic_of(primary_virtual.value())->first_slot +
                     e.slot]) {
                out.append(static_cast<int64_t>(virtual_base_offset(
                               t.layout, primary_virtual.value())) -
                           static_cast<int64_t>(t.base_offset) - at);
                continue;
            }
            int64_t location = 0;
            if (!subobject_location(
                    t, analysis.entity_table[f].enclosing.to_class(), location))
                unknown = true;
            out.append(location - at);
        }
    };
    for (auto [i, entry] : enumerate(analysis.vbase_entries.run(
             sd->first_vbase_entry, sd->vbase_entry_count))) {
        if (primary_virtual && i == shared)
            primary_vcalls();
        sema::Class v = entry;
        out.append(static_cast<int64_t>(virtual_base_offset(t.layout, v)) -
                   static_cast<int64_t>(t.base_offset) - at);
    }
    if (primary_virtual && shared >= sd->vbase_entry_count)
        primary_vcalls();
    /* the primary table of a virtual base: in the layout's table, or the
       construction table of a virtual base */
    Optional<sema::Class> virtual_base;
    if (g.virtual_primary)
        virtual_base = g.in_virtual_base;
    else if (!group && t.is_virtual)
        virtual_base = t.k;
    if (!virtual_base)
        return;
    const sema::Class virtual_class = virtual_base.value();
    Optional<const DynamicClass &> vd = analysis.dynamic_of(virtual_class);
    Optional<const DynamicClass &> kd = analysis.dynamic_of(t.k);
    OwnedArray<VcallEntry> entries;
    vcall_functions(virtual_class, entries);
    /* (a function whose vcall offset the primary virtual base's entries
       above already hold has none of its own) */
    OwnedArray<VcallEntry> shared_entries;
    if (primary_virtual)
        vcall_functions(primary_virtual.value(), shared_entries);
    for (const VcallEntry &e : entries) {
        bool counted = false;
        for (const VcallEntry &p : shared_entries)
            counted = counted || p.f == e.f ||
                      analysis.overrides_function(analysis.function_of(e.f),
                                                  analysis.function_of(p.f));
        if (counted)
            continue;
        const VtableGroup &vg =
            analysis.vtable_groups[vd->first_group + e.group];
        int64_t own = static_cast<int64_t>(vg.offset) +
                      analysis.vtable_adjustments[vg.first_slot + e.slot];
        /* the final overrider in k's table for the virtual base's
           subobject, if k is not the virtual base itself */
        EntityIndex f = e.f;
        if (group >= kd->group_count)
            f = analysis.vtable_slots[g.first_slot + e.slot];
        for (uint32_t h = 0; h < kd->group_count && t.k != virtual_class; h++) {
            const VtableGroup &kg = analysis.vtable_groups[kd->first_group + h];
            if (kg.in_virtual_base == virtual_class &&
                kg.offset_in_virtual == vg.offset &&
                kg.subobject_class == vg.subobject_class)
                f = analysis.vtable_slots[kg.first_slot + e.slot];
        }
        int64_t location = 0;
        if (f == e.f) {
            out.append(own);
            continue;
        }
        if (!subobject_location(
                t, analysis.entity_table[f].enclosing.to_class(), location))
            unknown = true;
        out.append(location - at);
    }
}

void VtableLayout::vcall_functions(sema::Class v,
                                   OwnedArray<VcallEntry> &out) const
{
    Optional<const DynamicClass &> vd = analysis.dynamic_of(v);
    for (uint32_t h = 0; h < vd->group_count; h++) {
        const VtableGroup &vg = analysis.vtable_groups[vd->first_group + h];
        if (vg.in_virtual_base)
            continue;
        for (uint32_t k = 0; k < vg.slot_count; k++) {
            sema::Function f = analysis.vtable_slots[vg.first_slot + k];
            bool repeated = false;
            for (const VcallEntry &e : out)
                repeated =
                    repeated || e.f == f ||
                    analysis.overrides_function(analysis.function_of(f),
                                                analysis.function_of(e.f));
            if (repeated)
                continue;
            VcallEntry e;
            e.f = f;
            e.group = h;
            e.slot = k;
            out.append(e);
        }
    }
}

EntityIndex VtableLayout::virtual_slot_own(const VtableGroup &g,
                                           uint32_t i) const
{
    Optional<const DynamicClass &> vd =
        analysis.dynamic_of(g.in_virtual_base.value());
    for (uint32_t h = 0; vd && h < vd->group_count; h++) {
        const VtableGroup &vg = analysis.vtable_groups[vd->first_group + h];
        if (!vg.in_virtual_base && vg.offset == g.offset_in_virtual &&
            vg.subobject_class == g.subobject_class)
            return analysis.vtable_slots[vg.first_slot + i];
    }
    return {};
}

/* the virtual base that ends k's primary base chain, whose virtual table
   pointer the chain's classes share ([abi:class-types] I); 0 if none */
Optional<sema::Class> VtableLayout::primary_virtual_class(sema::Class k) const
{
    for (;;) {
        Optional<const DynamicClass &> d = analysis.dynamic_of(k);
        if (!d || !d->primary_base)
            return {};
        sema::Class b = analysis.base_class_of(d->primary_base);
        if (d->primary_is_virtual)
            return b;
        k = b;
    }
}

uint32_t VtableLayout::vbase_offset_index(sema::Class k, sema::Class v) const
{
    Optional<const DynamicClass &> d = analysis.dynamic_of(k);
    uint32_t index = 0;
    while (d && index < d->vbase_entry_count &&
           analysis.vbase_entries[d->first_vbase_entry + index] != v)
        index++;
    if (!d || index == d->vbase_entry_count)
        return 0;
    /* the vcall offsets of a primary virtual base lie between its own
       vbase offsets and those of the classes deriving from it */
    uint32_t vcalls = 0;
    Optional<sema::Class> a = primary_virtual_class(k);
    if (a && analysis.dynamic_of(a.value())->vbase_entry_count <= index) {
        OwnedArray<VcallEntry> entries;
        vcall_functions(a.value(), entries);
        vcalls = entries.size();
    }
    return 3 + index + vcalls;
}

int64_t VtableLayout::vcall_offset_offset(
    const VtableGroup &g, uint32_t i, Optional<sema::Class> table_class) const
{
    if (!g.in_virtual_base) {
        /* the primary table of a class whose primary chain ends in a
           virtual base A: A's functions called through it find their
           overriders by A's vcall offsets, after A's vbase offsets */
        Optional<sema::Class> a =
            primary_virtual_class(g.subobject_class.value());
        /* (the table of a secondary base is the derived class's own: A is
           at a fixed place in it, a non-virtual adjustment is all that
           clang's thunk makes) */
        if (!a || g.offset)
            return 0;
        Optional<const DynamicClass &> ad = analysis.dynamic_of(a.value());
        if (i >= ad->slot_count)
            return 0;
        sema::Function own = analysis.vtable_slots[ad->first_slot + i];
        sema::Function overrider = analysis.vtable_slots[g.first_slot + i];
        if (own == overrider)
            return 0;
        /* (a table of the class itself calls its own function at the
           address it has: no thunk, clang's F::~F in F's table) */
        if (table_class &&
            analysis.entity_table[overrider].enclosing.to_class() ==
                table_class.value())
            return 0;
        OwnedArray<VcallEntry> entries;
        vcall_functions(a.value(), entries);
        for (uint32_t j = 0; j < entries.size(); j++)
            if (entries[j].f == own ||
                analysis.overrides_function(analysis.function_of(own),
                                            analysis.function_of(entries[j].f)))
                return -static_cast<int64_t>(analysis.pointer_size()) *
                       (3 + static_cast<int64_t>(ad->vbase_entry_count) + j);
        return 0;
    }
    if (!g.in_virtual_base || g.offset_in_virtual)
        return 0;
    EntityIndex own = virtual_slot_own(g, i);
    if (!own || own == analysis.vtable_slots[g.first_slot + i])
        return 0;
    OwnedArray<VcallEntry> entries;
    vcall_functions(g.in_virtual_base.value(), entries);
    /* (group_offsets' order, nearest first: the vbase offsets, but not when
       the subobject's primary base is a virtual one, whose vcall offsets
       come before them) */
    uint32_t vbases = 0;
    if (!primary_virtual_class(g.subobject_class.value()))
        vbases = analysis.dynamic_of(g.subobject_class.value())
                     ->vbase_entry_count;
    for (uint32_t j = 0; j < entries.size(); j++)
        if (entries[j].f == own ||
            analysis.overrides_function(analysis.function_of(own),
                                        analysis.function_of(entries[j].f)))
            return -static_cast<int64_t>(analysis.pointer_size()) *
                   (3 + static_cast<int64_t>(vbases) + j);
    return 0;
}

/* f is t.k, one of its virtual bases, a non-virtual base of it or of
   one of its virtual bases (one such subobject) */
bool VtableLayout::subobject_location(const TableSpec &t, sema::Class f,
                                      int64_t &out) const
{
    const sema::Class k = t.k, to = f;
    auto nonvirtual = [&](sema::Class from, int64_t at) {
        while (from != to) {
            sema::Field step = analysis.nonvirtual_step(from, to).value();
            at += static_cast<int64_t>(
                analysis.entity_table[step].details().offset);
            from = analysis.base_class_of(step);
        }
        return at;
    };
    if (to == k || analysis.nonvirtual_subobjects(k, to) == 1) {
        out = nonvirtual(k, 0);
        return true;
    }
    if (analysis.nonvirtual_subobjects(k, to))
        return false;
    uint32_t found = 0;
    for (sema::Class w : k.virtual_base_classes()) {
        if (w != to && analysis.nonvirtual_subobjects(w, to) != 1)
            continue;
        found++;
        out = nonvirtual(
            w, static_cast<int64_t>(virtual_base_offset(t.layout, w)) -
                   static_cast<int64_t>(t.base_offset));
    }
    return found == 1;
}

/* the table's groups in order: each included group's vbase and vcall
   offsets and its address point (UINT32_MAX for a group left out), and
   the table's length in pointers */
void VtableLayout::table_shape(const TableSpec &t, TableShape &out) const
{
    out.length = 0;
    out.vcall_unknown = false;
    out.points.clear();
    out.offsets.clear();
    out.first_offset.clear();
    for (uint32_t g = 0; g < group_count(t); g++) {
        out.first_offset.append(out.offsets.size());
        if (!group_included(t, g)) {
            out.points.append(UINT32_MAX);
            continue;
        }
        size_t before = out.offsets.size();
        group_offsets(t, g, out.offsets, out.vcall_unknown);
        out.length += static_cast<uint32_t>(out.offsets.size() - before) + 2;
        out.points.append(out.length);
        out.length += group(t, g).slot_count;
    }
    out.first_offset.append(out.offsets.size());
}

uint32_t VtableLayout::table_length(const TableSpec &t) const
{
    TableShape sh;
    table_shape(t, sh);
    return sh.length;
}

/*
 * [abi:vtable-ctor-vtt]: "The elements of the VTT array for a class D are
 * in this order: Primary virtual pointer ... Secondary VTTs: for each
 * direct non-virtual proper base class B of D that requires a VTT, in
 * declaration order, a sub-VTT for B-in-D, structured like the main VTT
 * for B ... Secondary virtual pointers: for each base class X which (a)
 * has virtual bases or is reachable along a virtual path from D, and (b)
 * is not a non-virtual primary base ... in inheritance graph preorder ...
 * Virtual VTTs: For each proper virtual base classes in inheritance graph
 * preorder, construct a sub-VTT".  The tables a sub-VTT's entries point
 * into are construction virtual tables, as clang's VTTBuilder makes them.
 */
void VtableLayout::vtt_of(sema::Class k, VttLayout &out) const
{
    out.k = k;
    out.tables.clear();
    out.entries.clear();
    out.subs.clear();
    vtt_tables(out, k, 0, false);
}

void VtableLayout::vtt_tables(VttLayout &out, sema::Class b, uint64_t at,
                              bool is_virtual) const
{
    if (!b.has_virtual_bases())
        return;
    if (b != out.k) {
        SubVtt sub;
        sub.of = b;
        sub.offset = at;
        sub.index = out.entries.size();
        out.subs.append(sub);
    }
    auto table = out.tables.size();
    TableSpec spec;
    spec.k = b;
    spec.layout = out.k;
    spec.base_offset = at;
    spec.construction = b != out.k;
    spec.is_virtual = is_virtual;
    out.tables.append(spec);
    vtt_pointer(out, at, table);
    for (sema::Base base_index : b.bases()) {
        const Entity &base = analysis.entity_table[base_index];
        if (!base.virtual_base)
            vtt_tables(out, base_index.cls(), at + base.details().offset,
                       false);
    }
    OwnedArray<sema::Class> seen;
    vtt_secondary_pointers(out, b, at, false, table, seen);
    if (b == out.k) {
        seen.clear();
        vtt_virtual(out, b, seen);
    }
}

/* the entry for the subobject of class b at offset at: the address point
   of the group of the table whose subobject that is */
void VtableLayout::vtt_pointer(VttLayout &out, uint64_t at,
                               uint32_t table) const
{
    const TableSpec &t = out.tables[table];
    for (uint32_t g = 0; g < group_count(t); g++)
        if (group_included(t, g) &&
            static_cast<int64_t>(t.base_offset) + group_location(t, g) ==
                static_cast<int64_t>(at)) {
            VttEntry e;
            e.table = table;
            e.group = g;
            out.entries.append(e);
            return;
        }
}

void VtableLayout::vtt_secondary_pointers(VttLayout &out, sema::Class b,
                                          uint64_t at, bool morally_virtual,
                                          uint32_t table,
                                          OwnedArray<sema::Class> &seen) const
{
    if (!b.has_virtual_bases() && !morally_virtual)
        return;
    Optional<const DynamicClass &> d = analysis.dynamic_of(b);
    for (sema::Base specifier : b.bases()) {
        const Entity &base = analysis.entity_table[specifier];
        sema::Class of = specifier.cls();
        if (!of.dynamic())
            continue;
        bool base_morally_virtual = morally_virtual, nonvirtual_primary = false;
        uint64_t base_at = 0;
        if (base.virtual_base) {
            if (!first_time(seen, of))
                continue;
            base_at = virtual_base_offset(out.k, of);
            base_morally_virtual = true;
        } else {
            base_at = at + base.details().offset;
            nonvirtual_primary = d && d->primary_base == specifier;
        }
        if (!nonvirtual_primary &&
            (of.has_virtual_bases() || base_morally_virtual))
            vtt_pointer(out, base_at, table);
        vtt_secondary_pointers(out, of, base_at, base_morally_virtual, table,
                               seen);
    }
}

void VtableLayout::vtt_virtual(VttLayout &out, sema::Class b,
                               OwnedArray<sema::Class> &seen) const
{
    for (sema::Base base_index : b.bases()) {
        const Entity &base = analysis.entity_table[base_index];
        sema::Class of = base_index.cls();
        if (base.virtual_base) {
            if (!first_time(seen, of))
                continue;
            vtt_tables(out, of, virtual_base_offset(out.k, of), true);
        }
        if (of.has_virtual_bases())
            vtt_virtual(out, of, seen);
    }
}

uint32_t VtableLayout::primary_virtual_vtt_index(sema::Class k) const
{
    if (!primary_virtual_class(k))
        return UINT32_MAX;
    VttLayout layout;
    vtt_of(k, layout);
    /* (after the primary pointer, the one other entry for its group) */
    for (uint32_t i = 1; i < layout.entries.size(); i++)
        if (!layout.entries[i].table && !layout.entries[i].group)
            return i;
    return UINT32_MAX;
}

uint32_t VtableLayout::sub_vtt_index(sema::Class k, sema::Class b,
                                     uint64_t offset) const
{
    VttLayout layout;
    vtt_of(k, layout);
    for (const SubVtt &sub : layout.subs)
        if (sub.of == b && sub.offset == offset)
            return sub.index;
    return UINT32_MAX;
}

} // namespace cplusplus
