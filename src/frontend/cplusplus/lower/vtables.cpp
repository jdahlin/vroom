/* vtables.cpp: virtual tables and VTTs: their layout and definitions (lower-internal.h) */
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* ---- definitions ---------------------------------------------------- */

/* [abi:vtable-components]: the array of class k's virtual table: the
   offset to top, the RTTI pointer (null with -fno-rtti), then a
   function pointer per slot */
cc::AstQualifiedType CLowering::vtable_type(EntityIndex k)
{
    TableSpec t;
    t.k = k;
    t.layout = k;
    return cc::ast_builder_type_array(c, pointer_to(void_type), table_length(t),
                                      true);
}

/* [temp.explicit]/11, [abi:vague-vtable] [impl.clang]: the virtual table,
   VTT and type_info of a class that an explicit instantiation declaration
   names (or a member class of one) are the unit's with the definition, with
   or without a key function */
bool CLowering::tables_elsewhere(EntityIndex k) const
{
    if (class_internal(k))
        return false;
    for (EntityIndex e = k;
         e && analysis.entity_table[e].kind == Entity::Kind::ClassType;
         e = analysis.entity_table[e].enclosing) {
        EntityDetails::InstantiationKind kind =
            analysis.entity_table[e].details().explicitly_instantiated;
        if (kind != EntityDetails::InstantiationKind::None)
            return kind == EntityDetails::InstantiationKind::Declaration;
    }
    return false;
}

/*
 * [abi:vague-vtable]: "If the class has a key function ..., the virtual
 * table is emitted in the object file containing the definition of the
 * key function"; else it is emitted where it is used, each copy weak so
 * that they link as one, in a COMDAT group (as an inline function's,
 * symbol_linkage).  A class without linkage has a local one.
 */
uint32_t CLowering::vtable(EntityIndex k, TokenIndex at)
{
    if (vtables[k])
        return vtables[k];
    const DynamicClass *d = analysis.dynamic_of(k);
    if (!d)
        return fail("the virtual table of a class that is not dynamic", at);
    /* (its vcall and vbase offsets are not laid out: the record's layout
       refuses it too, but a key function alone never lays the record out) */
    OwnedBuffer name;
    if (!itanium_vtable_name(analysis, tokens.pp, k, name.get()))
        return fail("a virtual table whose symbol is not mangled", at);
    const Entity &x = analysis.entity_table[k];
    /* [abi:vague-vtable]: a template specialization's tables, and those of
       a key function declared inline after the class, are emitted where
       used */
    EntityIndex key = d->key_function;
    if (key && ((x.instantiation && !analysis.is_explicit_specialization(k)) ||
                analysis.entity_table[key].inline_))
        key = 0;
    bool elsewhere = tables_elsewhere(k);
    bool here = !elsewhere && (!key || analysis.entity_table[key].defined);
    int storage = cc::AstStorageNone;
    uint32_t flags = cc::AstSymbolFlagGlobal;
    if (!key && !elsewhere)
        flags |= cc::AstSymbolFlagLinkonce | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
    if (class_internal(k)) {
        storage = cc::AstStorageStatic;
        flags = cc::AstSymbolFlagGlobal;
    }
    if (!here)
        storage = cc::AstStorageExtern;
    cc::AstQualifiedType array = vtable_type(k);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                                        name.size(), array, storage, flags, 0);
    vtables[k] = s;
    if (!class_internal(k))
        class_symbol_visibility(analysis.entity_table[k].type.unqualified(), s);
    cc::ast_builder_toplevel(c, s);
    if (here) {
        TableSpec t;
        t.k = k;
        t.layout = k;
        if (!table_definition(t, s, at))
            return 0;
    }
    if (x.details().virtual_base_count && !vtt_define(k, s, storage, flags, at))
        return 0;
    return s;
}

uint32_t CLowering::address_point(EntityIndex k, uint32_t group, TokenIndex at)
{
    TableSpec t;
    t.k = k;
    t.layout = k;
    uint32_t s = vtable(k, at);
    if (!s)
        return 0;
    Shape sh;
    table_shape(t, sh);
    return element_address(s, vtable_type(k), sh.points[group]);
}

/* ---- virtual bases ([class.mi]/4) ---------------------------------- */

uint64_t CLowering::virtual_base_offset(EntityIndex layout, EntityIndex v) const
{
    return analysis.entity_table[analysis.virtual_base_of(layout, v)]
        .details()
        .offset;
}

int64_t CLowering::group_location(const TableSpec &t, uint32_t group) const
{
    const VtableGroup &g =
        analysis.vtable_groups[analysis.dynamic_of(t.k)->first_group + group];
    if (!g.in_virtual_base)
        return static_cast<int64_t>(g.offset);
    return static_cast<int64_t>(
               virtual_base_offset(t.layout, g.in_virtual_base) +
               g.offset_in_virtual) -
           static_cast<int64_t>(t.base_offset);
}

/* [abi:vtable-ctor-entries]: "Some of the base class subobjects may not
   need construction virtual tables": [impl.clang] those of non-virtual
   bases without virtual bases */
bool CLowering::group_included(const TableSpec &t, uint32_t group) const
{
    if (!t.construction || !group)
        return true;
    const VtableGroup &g =
        analysis.vtable_groups[analysis.dynamic_of(t.k)->first_group + group];
    return g.in_virtual_base || analysis.entity_table[g.subobject_class]
                                    .details()
                                    .virtual_base_count;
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
void CLowering::group_offsets(const TableSpec &t, uint32_t group,
                              OwnedArray<int64_t> &out) const
{
    const VtableGroup &g =
        analysis.vtable_groups[analysis.dynamic_of(t.k)->first_group + group];
    int64_t at = group_location(t, group);
    const DynamicClass *sd = analysis.dynamic_of(g.subobject_class);
    /* [abi:vtable-components]: in the primary virtual table of a class
       whose primary base chain ends in a virtual base A, A's own entries
       (its vbase offsets, then its vcall offsets) are nearest the address
       point, "the vcall and vbase offsets added by the derived class all
       come before" them.  (A table of a virtual base whose own primary
       base is virtual is not laid out: vcall_unknown) */
    EntityIndex primary_virtual = primary_virtual_class(g.subobject_class);
    if (primary_virtual && g.in_virtual_base) {
        vcall_unknown = true;
        primary_virtual = {};
    }
    uint32_t shared = 0;
    if (primary_virtual)
        shared = analysis.dynamic_of(primary_virtual)->vbase_entry_count;
    auto primary_vcalls = [&]() {
        OwnedArray<VcallEntry> entries;
        vcall_functions(primary_virtual, entries);
        const DynamicClass *vd = analysis.dynamic_of(primary_virtual);
        for (const VcallEntry &e : entries) {
            if (e.group) {
                vcall_unknown = true;
                out.append(0);
                continue;
            }
            EntityIndex original =
                analysis.vtable_slots[vd->first_slot + e.slot];
            EntityIndex f = analysis.vtable_slots[g.first_slot + e.slot];
            int64_t location = 0;
            if (f == original) {
                out.append(0);
                continue;
            }
            if (!subobject_location(t, analysis.entity_table[f].enclosing,
                                    location))
                vcall_unknown = true;
            out.append(location - at);
        }
    };
    for (uint32_t i = 0; i < sd->vbase_entry_count; i++) {
        if (primary_virtual && i == shared)
            primary_vcalls();
        EntityIndex v = analysis.vbase_entries[sd->first_vbase_entry + i];
        out.append(static_cast<int64_t>(virtual_base_offset(t.layout, v)) -
                   static_cast<int64_t>(t.base_offset) - at);
    }
    if (primary_virtual && shared >= sd->vbase_entry_count)
        primary_vcalls();
    /* the primary table of a virtual base: in the layout's table, or the
       construction table of a virtual base */
    EntityIndex virtual_class = 0;
    if (g.virtual_primary)
        virtual_class = g.in_virtual_base;
    else if (!group && t.is_virtual)
        virtual_class = t.k;
    if (!virtual_class)
        return;
    const DynamicClass *vd = analysis.dynamic_of(virtual_class);
    const DynamicClass *kd = analysis.dynamic_of(t.k);
    OwnedArray<VcallEntry> entries;
    vcall_functions(virtual_class, entries);
    for (const VcallEntry &e : entries) {
        const VtableGroup &vg =
            analysis.vtable_groups[vd->first_group + e.group];
        int64_t own = static_cast<int64_t>(vg.offset) +
                      analysis.vtable_adjustments[vg.first_slot + e.slot];
        /* the final overrider in k's table for the virtual base's
           subobject, if k is not the virtual base itself */
        EntityIndex f = e.f;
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
        if (!subobject_location(t, analysis.entity_table[f].enclosing,
                                location))
            vcall_unknown = true;
        out.append(location - at);
    }
}

void CLowering::vcall_functions(EntityIndex v,
                                OwnedArray<VcallEntry> &out) const
{
    const DynamicClass *vd = analysis.dynamic_of(v);
    for (uint32_t h = 0; h < vd->group_count; h++) {
        const VtableGroup &vg = analysis.vtable_groups[vd->first_group + h];
        if (vg.in_virtual_base)
            continue;
        for (uint32_t k = 0; k < vg.slot_count; k++) {
            EntityIndex f = analysis.vtable_slots[vg.first_slot + k];
            bool repeated = false;
            for (const VcallEntry &e : out)
                repeated =
                    repeated || e.f == f || analysis.overrides_function(f, e.f);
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

EntityIndex CLowering::virtual_slot_own(const VtableGroup &g, uint32_t i) const
{
    const DynamicClass *vd = analysis.dynamic_of(g.in_virtual_base);
    for (uint32_t h = 0; vd && h < vd->group_count; h++) {
        const VtableGroup &vg = analysis.vtable_groups[vd->first_group + h];
        if (!vg.in_virtual_base && vg.offset == g.offset_in_virtual &&
            vg.subobject_class == g.subobject_class)
            return analysis.vtable_slots[vg.first_slot + i];
    }
    return 0;
}

/* the virtual base that ends k's primary base chain, whose virtual table
   pointer the chain's classes share ([abi:class-types] I); 0 if none */
EntityIndex CLowering::primary_virtual_class(EntityIndex k) const
{
    for (;;) {
        const DynamicClass *d = analysis.dynamic_of(k);
        if (!d || !d->primary_base)
            return EntityIndex{};
        EntityIndex b =
            record(analysis.entity_table[d->primary_base].type).entity;
        if (d->primary_is_virtual)
            return b;
        k = b;
    }
}

int64_t CLowering::vcall_offset_offset(const VtableGroup &g, uint32_t i) const
{
    if (!g.in_virtual_base) {
        /* the primary table of a class whose primary chain ends in a
           virtual base A: A's functions called through it find their
           overriders by A's vcall offsets, after A's vbase offsets */
        EntityIndex a = primary_virtual_class(g.subobject_class);
        /* (the table of a secondary base is the derived class's own: A is
           at a fixed place in it, a non-virtual adjustment is all that
           clang's thunk makes) */
        if (!a || g.offset)
            return 0;
        const DynamicClass *ad = analysis.dynamic_of(a);
        if (i >= ad->slot_count)
            return 0;
        EntityIndex own = analysis.vtable_slots[ad->first_slot + i];
        if (own == analysis.vtable_slots[g.first_slot + i])
            return 0;
        OwnedArray<VcallEntry> entries;
        vcall_functions(a, entries);
        for (uint32_t j = 0; j < entries.size(); j++)
            if (entries[j].f == own ||
                analysis.overrides_function(own, entries[j].f))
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
    vcall_functions(g.in_virtual_base, entries);
    const DynamicClass *sd = analysis.dynamic_of(g.subobject_class);
    for (uint32_t j = 0; j < entries.size(); j++)
        if (entries[j].f == own ||
            analysis.overrides_function(own, entries[j].f))
            return -static_cast<int64_t>(analysis.pointer_size()) *
                   (3 + static_cast<int64_t>(sd->vbase_entry_count) + j);
    return 0;
}

/* f is t.k, one of its virtual bases, a non-virtual base of it or of
   one of its virtual bases (one such subobject) */
bool CLowering::subobject_location(const TableSpec &t, EntityIndex f,
                                   int64_t &out) const
{
    auto nonvirtual = [&](EntityIndex from, int64_t at) {
        while (from != f) {
            EntityIndex step = analysis.nonvirtual_step(from, f);
            at += static_cast<int64_t>(
                analysis.entity_table[step].details().offset);
            from = record(analysis.entity_table[step].type).entity;
        }
        return at;
    };
    if (f == t.k || analysis.nonvirtual_subobjects(t.k, f) == 1) {
        out = nonvirtual(t.k, 0);
        return true;
    }
    if (analysis.nonvirtual_subobjects(t.k, f))
        return false;
    uint32_t found = 0;
    const Entity &x = analysis.entity_table[t.k];
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        EntityIndex w =
            record(analysis
                       .entity_table[analysis.class_virtual_bases
                                         [x.details().first_virtual_base + i]]
                       .type)
                .entity;
        if (w != f && analysis.nonvirtual_subobjects(w, f) != 1)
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
void CLowering::table_shape(const TableSpec &t, Shape &out) const
{
    const DynamicClass *d = analysis.dynamic_of(t.k);
    out.length = 0;
    out.points.clear();
    out.offsets.clear();
    out.first_offset.clear();
    for (uint32_t g = 0; g < d->group_count; g++) {
        out.first_offset.append(static_cast<uint32_t>(out.offsets.size()));
        if (!group_included(t, g)) {
            out.points.append(UINT32_MAX);
            continue;
        }
        size_t before = out.offsets.size();
        group_offsets(t, g, out.offsets);
        out.length += static_cast<uint32_t>(out.offsets.size() - before) + 2;
        out.points.append(out.length);
        out.length += analysis.vtable_groups[d->first_group + g].slot_count;
    }
    out.first_offset.append(static_cast<uint32_t>(out.offsets.size()));
}

uint32_t CLowering::table_length(const TableSpec &t) const
{
    Shape sh;
    table_shape(t, sh);
    return sh.length;
}

/* an array variable s of type array defined by its (index, index, value)
   runs */
/* a table of pointer-sized entries as bytes and addresses: an entry with a
   symbol is that symbol's address plus value, else the number value */
void CLowering::define_table(uint32_t s, const OwnedArray<TableEntry> &entries)
{
    OwnedArray<uint8_t> bytes;
    bytes.resize(entries.size() * 8);
    OwnedArray<cc::RawRelocation> relocations;
    for (size_t i = 0; i < entries.size(); i++) {
        const TableEntry &e = entries[i];
        if (e.symbol) {
            cc::ast_builder_symbol_flags_add(c, e.symbol,
                                             cc::AstSymbolFlagUsed);
            relocations.append({.offset = static_cast<uint32_t>(i * 8),
                                .reference = e.symbol,
                                .addend = e.value,
                                .size = 8});
            continue;
        }
        for (uint32_t k = 0; k < 8; k++)
            bytes[i * 8 + k] =
                static_cast<uint8_t>(static_cast<uint64_t>(e.value) >> (8 * k));
    }
    cc::ast_builder_symbol_raw_data(
        c, s, bytes.data(), static_cast<uint32_t>(bytes.size()),
        relocations.data(), static_cast<uint32_t>(relocations.size()));
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
}

void CLowering::define_array(uint32_t s, cc::AstQualifiedType array,
                             const OwnedArray<uint32_t> &runs)
{
    auto count = static_cast<uint32_t>(runs.size());
    cc::ast_builder_symbol_body(
        c, s,
        make(cc::AstNodeInitializer, array, 0,
             cc::ast_builder_list(c, runs.data(), count), count / 3, 1, 0));
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
}

uint32_t CLowering::element_address(uint32_t s, cc::AstQualifiedType array,
                                    uint32_t index)
{
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType vpp = pointer_to(vp);
    uint32_t table = c_variable(c, s, array);
    address_taken(table);
    uint32_t element =
        make(cc::AstNodeIndex, vp, cast(table, vpp, cc::AstCastArrayDecay),
             to_ptrdiff(cc::ast_builder_integer(
                 c, cc::ast_builder_type_basic(cc::AstTypeInt), index)),
             0, 0, cc::AstNodeFlagLvalue);
    return address_of(element, vpp);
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
void CLowering::vtt_of(EntityIndex k, VttLayout &out) const
{
    out.k = k;
    out.tables.clear();
    out.entries.clear();
    out.subs.clear();
    vtt_tables(out, k, 0, false);
}

void CLowering::vtt_tables(VttLayout &out, EntityIndex b, uint64_t at,
                           bool is_virtual) const
{
    const Entity &x = analysis.entity_table[b];
    if (!x.details().virtual_base_count)
        return;
    if (b != out.k) {
        SubVtt sub;
        sub.of = b;
        sub.offset = at;
        sub.index = static_cast<uint32_t>(out.entries.size());
        out.subs.append(sub);
    }
    auto table = static_cast<uint32_t>(out.tables.size());
    TableSpec spec;
    spec.k = b;
    spec.layout = out.k;
    spec.base_offset = at;
    spec.construction = b != out.k;
    spec.is_virtual = is_virtual;
    out.tables.append(spec);
    vtt_pointer(out, at, table);
    for (EntityIndex base_index : analysis.bases_of(x)) {
        const Entity &base = analysis.entity_table[base_index];
        if (!base.virtual_base)
            vtt_tables(out, record(base.type).entity,
                       at + base.details().offset, false);
    }
    OwnedArray<EntityIndex> seen;
    vtt_secondary_pointers(out, b, at, false, table, seen);
    if (b == out.k) {
        seen.clear();
        vtt_virtual(out, b, seen);
    }
}

/* the entry for the subobject of class b at offset at: the address point
   of the group of the table whose subobject that is */
void CLowering::vtt_pointer(VttLayout &out, uint64_t at, uint32_t table) const
{
    const TableSpec &t = out.tables[table];
    const DynamicClass *d = analysis.dynamic_of(t.k);
    for (uint32_t g = 0; g < d->group_count; g++)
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

void CLowering::vtt_secondary_pointers(VttLayout &out, EntityIndex b,
                                       uint64_t at, bool morally_virtual,
                                       uint32_t table,
                                       OwnedArray<EntityIndex> &seen) const
{
    const Entity &x = analysis.entity_table[b];
    if (!x.details().virtual_base_count && !morally_virtual)
        return;
    const DynamicClass *d = analysis.dynamic_of(b);
    for (EntityIndex specifier : analysis.bases_of(x)) {
        const Entity &base = analysis.entity_table[specifier];
        EntityIndex of = record(base.type).entity;
        if (!analysis.entity_table[of].details().dynamic)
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
            (analysis.entity_table[of].details().virtual_base_count ||
             base_morally_virtual))
            vtt_pointer(out, base_at, table);
        vtt_secondary_pointers(out, of, base_at, base_morally_virtual, table,
                               seen);
    }
}

void CLowering::vtt_virtual(VttLayout &out, EntityIndex b,
                            OwnedArray<EntityIndex> &seen) const
{
    const Entity &x = analysis.entity_table[b];
    for (EntityIndex base_index : analysis.bases_of(x)) {
        const Entity &base = analysis.entity_table[base_index];
        EntityIndex of = record(base.type).entity;
        if (base.virtual_base) {
            if (!first_time(seen, of))
                continue;
            vtt_tables(out, of, virtual_base_offset(out.k, of), true);
        }
        if (analysis.entity_table[of].details().virtual_base_count)
            vtt_virtual(out, of, seen);
    }
}

uint32_t CLowering::sub_vtt_index(EntityIndex k, EntityIndex b,
                                  uint64_t offset) const
{
    VttLayout layout;
    vtt_of(k, layout);
    for (const SubVtt &sub : layout.subs)
        if (sub.of == b && sub.offset == offset)
            return sub.index;
    return UINT32_MAX;
}

/*
 * The definition of a virtual table: per included group, its vcall and
 * vbase offsets (furthest from the address point first), the offset to
 * top, the RTTI pointer (null with -fno-rtti), then a function
 * pointer per slot ([abi:vtable-components]).  A construction virtual
 * table's offsets to top are from k's subobject ([abi:vtable-ctor-entries]:
 * "The offset-to-top fields refer to B").
 */
bool CLowering::table_definition(const TableSpec &t, uint32_t s, TokenIndex at)
{
    const DynamicClass *d = analysis.dynamic_of(t.k);
    Shape sh;
    table_shape(t, sh);
    OwnedArray<uint32_t> runs;
    cc::AstQualifiedType vp = pointer_to(void_type);
    auto entry = [&](uint32_t index, uint32_t value) {
        runs.append(index);
        runs.append(index);
        runs.append(value);
    };
    auto integer = [&](uint32_t index, int64_t value) {
        if (value)
            entry(index,
                  cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_ptrdiff(c),
                           static_cast<int64_t>(static_cast<uint64_t>(value))),
                       vp, cc::AstCastIntegerToPointer));
    };
    for (uint32_t g = 0; g < d->group_count; g++) {
        uint32_t point = sh.points[g];
        if (point == UINT32_MAX)
            continue;
        const VtableGroup &group = analysis.vtable_groups[d->first_group + g];
        /* the offsets, nearest the address point first; then the offset
           to top, "the displacement to the top of the object from the
           location within the object of the virtual table pointer that
           addresses this virtual table" */
        for (uint32_t i = sh.first_offset[g], k = 3; i < sh.first_offset[g + 1];
             i++, k++)
            integer(point - k, sh.offsets[i]);
        integer(point - 2, -group_location(t, g));
        /* [abi:vtable-components]: "typeinfo pointer": the type_info
           object of the class whose table this is ([impl.clang]: the same
           in each of its groups) */
        if (rtti) {
            uint32_t ti = typeinfo_address(
                analysis.entity_table[t.k].type.unqualified(), at);
            if (!ti)
                return false;
            entry(point - 1, ti);
        }
        for (uint32_t i = 0; i < group.slot_count; i++) {
            uint32_t slot = group.first_slot + i;
            EntityIndex f = analysis.vtable_slots[slot];
            int64_t adjustment = analysis.vtable_adjustments[slot];
            /* [abi:mangling-special-thunks]: an overrider outside the
               virtual base whose table this is: its virtual thunk */
            int64_t vcall = vcall_offset_offset(group, i);
            /* [abi:vtable-components]: a virtual destructor's pair of
               entries, the complete object destructor (the variant its
               calls use: D2 for an inline one, as clang) and the deleting
               one; [abi:pure-virtual]: a pure virtual function's slot */
            bool destructor = analysis.entity_table[f].special ==
                              Entity::SpecialMember::Destructor;
            bool deleting =
                destructor && i && analysis.vtable_slots[slot - 1] == f;
            cc::AstQualifiedType ft = entity_type(f, at);
            uint32_t target = 0;
            if (destructor && analysis.entity_table[f].deleted) {
                /* [abi:pure-virtual]: a deleted virtual function's slot
                   points at __cxa_deleted_virtual, as for a destructor
                   defined as deleted ([class.dtor]/6) */
                ft = cc::ast_builder_type_function(c, void_type, nullptr, 0,
                                                   false);
                if (!deleted_virtual) {
                    deleted_virtual = cc::ast_builder_symbol(
                        c, cc::AstSymbolFunction, "__cxa_deleted_virtual", 21,
                        ft, cc::AstStorageNone, cc::AstSymbolFlagGlobal, 0);
                    cc::ast_builder_toplevel(c, deleted_virtual);
                }
                target = deleted_virtual;
            } else if (analysis.entity_table[f].pure && !destructor) {
                ft = cc::ast_builder_type_function(c, void_type, nullptr, 0,
                                                   false);
                if (!pure_virtual) {
                    pure_virtual = cc::ast_builder_symbol(
                        c, cc::AstSymbolFunction, "__cxa_pure_virtual", 18, ft,
                        cc::AstStorageNone, cc::AstSymbolFlagGlobal, 0);
                    cc::ast_builder_toplevel(c, pure_virtual);
                }
                target = pure_virtual;
            } else if (deleting && !deleting_destructor(f, at, false)) {
                return false;
            } else if (vcall || adjustment) {
                int variant = 2;
                if (destructor)
                    variant = !deleting;
                /* the function itself is used by its thunk: defined
                   where it is, as when its slot is called directly */
                uint32_t body = 0;
                if (destructor)
                    body = special_callee(f, at);
                else
                    body = symbol(f, at);
                if (!body)
                    return false;
                target = thunk(f, adjustment, at, vcall, variant);
            } else if (deleting) {
                target = deleting_symbols[f];
            } else if (destructor) {
                target = special_callee(f, at);
            } else {
                target = symbol(f, at);
            }
            if (!target)
                return false;
            cc::ast_builder_symbol_flags_add(c, target,
                                             cc::AstSymbolFlagUsed |
                                                 cc::AstSymbolFlagAddressTaken);
            uint32_t function =
                cast(make(cc::AstNodeVariable, ft, target, 0, 0, 0, 0),
                     pointer_to(ft), cc::AstCastFunctionDecay);
            entry(point + i, cast(function, vp, cc::AstCastPointerToPointer));
        }
    }
    if (vcall_unknown)
        return fail("a vcall offset whose final overrider's subobject is not "
                    "found once",
                    at);
    define_array(s, cc::ast_builder_type_array(c, vp, sh.length, true), runs);
    return true;
}

/*
 * [abi:vtable-ctor-layout]: "The construction virtual tables for a
 * complete object are emitted in the same object file as the virtual
 * table", and the VTT with them, with the virtual table's linkage
 * ([impl.clang]: _ZTT <type>, _ZTC <type> <offset> _ <base type>).
 */
uint32_t CLowering::vtt(EntityIndex k, TokenIndex at)
{
    if (!vtable(k, at))
        return 0;
    if (!vtts[k])
        return fail("a VTT not made with its virtual table", at);
    cc::ast_builder_symbol_flags_add(c, vtts[k], cc::AstSymbolFlagUsed);
    return vtts[k];
}

uint32_t CLowering::vtt_define(EntityIndex k, uint32_t table, int storage,
                               uint32_t flags, TokenIndex at)
{
    OwnedBuffer name;
    if (!itanium_vtt_name(analysis, tokens.pp, k, name.get()))
        return fail("a VTT whose symbol is not mangled", at);
    VttLayout layout;
    vtt_of(k, layout);
    cc::AstQualifiedType vp = pointer_to(void_type);
    cc::AstQualifiedType array =
        cc::ast_builder_type_array(c, vp, layout.entries.size(), true);
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                                        name.size(), array, storage, flags, 0);
    vtts[k] = s;
    if (storage != cc::AstStorageStatic)
        class_symbol_visibility(analysis.entity_table[k].type.unqualified(), s);
    cc::ast_builder_toplevel(c, s);
    if (storage == cc::AstStorageExtern)
        return s;
    /* [impl.clang]: emitted with the virtual table, used or not */
    cc::ast_builder_symbol_keep(c, s);
    /* the tables, then the entries */
    OwnedArray<uint32_t> symbols_of;
    OwnedArray<cc::AstQualifiedType> types_of;
    for (const TableSpec &t : layout.tables) {
        if (!t.construction) {
            symbols_of.append(table);
            types_of.append(vtable_type(k));
            continue;
        }
        name.clear();
        if (!itanium_construction_vtable_name(analysis, tokens.pp, k,
                                              t.base_offset, t.k, name.get()))
            return fail("a construction virtual table whose symbol is not "
                        "mangled yet",
                        at);
        cc::AstQualifiedType ta =
            cc::ast_builder_type_array(c, vp, table_length(t), true);
        uint32_t ts =
            cc::ast_builder_symbol(c, cc::AstSymbolVariable, name.data(),
                                   name.size(), ta, storage, flags, 0);
        if (storage != cc::AstStorageStatic)
            class_symbol_visibility(analysis.entity_table[k].type.unqualified(),
                                    ts);
        cc::ast_builder_toplevel(c, ts);
        if (!table_definition(t, ts, at))
            return 0;
        symbols_of.append(ts);
        types_of.append(ta);
    }
    OwnedArray<uint32_t> runs;
    Shape sh;
    for (uint32_t i = 0; i < layout.entries.size(); i++) {
        const VttEntry &e = layout.entries[i];
        table_shape(layout.tables[e.table], sh);
        uint32_t point = sh.points[e.group];
        runs.append(i);
        runs.append(i);
        runs.append(
            cast(element_address(symbols_of[e.table], types_of[e.table], point),
                 vp, cc::AstCastPointerToPointer));
    }
    define_array(s, array, runs);
    return s;
}

} // namespace cplusplus::lowering
