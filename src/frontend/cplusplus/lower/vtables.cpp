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
    return cc::ast_builder_type_array(c, pointer_to(void_type),
                                      vtable_layout.table_length(t), true);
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
    TableShape sh;
    vtable_layout.table_shape(t, sh);
    return element_address(s, vtable_type(k), sh.points[group]);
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
    TableShape sh;
    vtable_layout.table_shape(t, sh);
    OwnedArray<TableEntry> entries;
    entries.resize(sh.length);
    for (TableEntry &e : entries)
        e = {};
    auto integer = [&](uint32_t index, int64_t value) {
        entries[index] = {.value = value};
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
        integer(point - 2, -vtable_layout.group_location(t, g));
        /* [abi:vtable-components]: "typeinfo pointer": the type_info
           object of the class whose table this is ([impl.clang]: the same
           in each of its groups) */
        if (rtti) {
            uint32_t ti =
                typeinfo(analysis.entity_table[t.k].type.unqualified(), at);
            if (!ti)
                return false;
            entries[point - 1] = {.symbol = ti};
        }
        for (uint32_t i = 0; i < group.slot_count; i++) {
            uint32_t slot = group.first_slot + i;
            EntityIndex f = analysis.vtable_slots[slot];
            int64_t adjustment = analysis.vtable_adjustments[slot];
            /* [abi:mangling-special-thunks]: an overrider outside the
               virtual base whose table this is: its virtual thunk */
            int64_t vcall = vtable_layout.vcall_offset_offset(group, i);
            /* [abi:vtable-components]: a virtual destructor's pair of
               entries, the complete object destructor (the variant its
               calls use: D2 for an inline one, as clang) and the deleting
               one; [abi:pure-virtual]: a pure virtual function's slot */
            bool destructor = analysis.entity_table[f].special ==
                              Entity::SpecialMember::Destructor;
            bool deleting =
                destructor && i && analysis.vtable_slots[slot - 1] == f;
            uint32_t target = 0;
            if (destructor && analysis.entity_table[f].deleted) {
                /* [abi:pure-virtual]: a deleted virtual function's slot
                   points at __cxa_deleted_virtual, as for a destructor
                   defined as deleted ([class.dtor]/6) */
                if (!deleted_virtual) {
                    deleted_virtual = cc::ast_builder_symbol(
                        c, cc::AstSymbolFunction, "__cxa_deleted_virtual", 21,
                        cc::ast_builder_type_function(c, void_type, nullptr, 0,
                                                      false),
                        cc::AstStorageNone, cc::AstSymbolFlagGlobal, 0);
                    cc::ast_builder_toplevel(c, deleted_virtual);
                }
                target = deleted_virtual;
            } else if (analysis.entity_table[f].pure && !destructor) {
                if (!pure_virtual) {
                    pure_virtual = cc::ast_builder_symbol(
                        c, cc::AstSymbolFunction, "__cxa_pure_virtual", 18,
                        cc::ast_builder_type_function(c, void_type, nullptr, 0,
                                                      false),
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
            entries[point + i] = {.symbol = target};
        }
    }
    if (vtable_layout.vcall_unknown)
        return fail("a vcall offset whose final overrider's subobject is not "
                    "found once",
                    at);
    define_table(s, entries);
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
    vtable_layout.vtt_of(k, layout);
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
        cc::AstQualifiedType ta = cc::ast_builder_type_array(
            c, vp, vtable_layout.table_length(t), true);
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
    OwnedArray<TableEntry> entries;
    entries.resize(layout.entries.size());
    for (TableEntry &e : entries)
        e = {};
    TableShape sh;
    for (uint32_t i = 0; i < layout.entries.size(); i++) {
        const VttEntry &e = layout.entries[i];
        vtable_layout.table_shape(layout.tables[e.table], sh);
        uint32_t point = sh.points[e.group];
        entries[i] = {.symbol = symbols_of[e.table],
                      .value = static_cast<int64_t>(point) * 8};
    }
    define_table(s, entries);
    return s;
}

} // namespace cplusplus::lowering
