#ifndef VCC_CPLUSPLUS_VTABLE_LAYOUT_H
#define VCC_CPLUSPLUS_VTABLE_LAYOUT_H

/*
 * [abi:vtable-components], [abi:vtable-ctor], [abi:vtable-ctor-vtt]: where
 * everything is in a class's virtual tables and VTT, computed from the
 * analysis alone (no C AST), so both lowerings and later the direct
 * emission of the tables use it (doc/PLAN-cxx-emit.md U3).
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [abi:vtable-ctor]: a virtual table group as laid out for class k whose
   subobject is at base_offset in an object of class layout: k's own
   (k == layout) or a construction virtual table, which leaves out the
   tables of non-virtual bases without virtual bases
   ([abi:vtable-ctor-entries]) */
struct TableSpec {
    sema::Class k, layout;
    uint64_t base_offset = 0;
    /* a construction virtual table; of a virtual base of layout */
    bool construction = false, is_virtual = false;
};

/* the number of pointers of the table, and the index of group's address
   point in it (UINT32_MAX if left out) */
struct TableShape {
    uint32_t length = 0;
    OwnedArray<uint32_t> points, first_offset;
    OwnedArray<int64_t> offsets;
    /* a vcall offset's overrider was not located: the table is refused */
    bool vcall_unknown = false;
};

/* [abi:vtable-ctor-vtt]: the VTT of class k: its virtual tables (the first
   k's own, the others construction virtual tables), its entries (a table's
   group's address point each), and where each base's sub-VTT starts */
struct VttEntry {
    uint32_t table = 0, group = 0;
};
struct SubVtt {
    sema::Class of;
    uint64_t offset = 0;
    uint32_t index = 0;
};
struct VttLayout {
    sema::Class k;
    OwnedArray<TableSpec> tables;
    OwnedArray<VttEntry> entries;
    OwnedArray<SubVtt> subs;
};

/* [abi:vtable-components]: the functions of virtual base v's vcall offsets,
   in order (v's own final overriders: the first of each signature in its
   tables not in its virtual bases) */
struct VcallEntry {
    EntityIndex f;
    uint32_t group = 0, slot = 0;
};

class VtableLayout
{
  public:
    explicit VtableLayout(const SemanticAnalysis &analysis) : analysis(analysis)
    {
    }

    uint64_t virtual_base_offset(sema::Class layout, sema::Class v) const;
    /* a table's groups: k's, then, in a construction table where k's
       primary virtual base is not at k's address in the layout (another
       base claimed it), one for that base */
    uint32_t group_count(const TableSpec &t) const;
    VtableGroup group(const TableSpec &t, uint32_t g) const;
    /* the entry of k's own VTT for its primary virtual base's virtual
       table pointer; UINT32_MAX if k has none */
    uint32_t primary_virtual_vtt_index(sema::Class k) const;
    /* the offset of group's subobject from k's in the table's layout */
    int64_t group_location(const TableSpec &t, uint32_t group) const;
    bool group_included(const TableSpec &t, uint32_t group) const;
    /* [abi:vtable-components]: the vbase and vcall offsets before group's
       offset to top, nearest the address point first */
    void group_offsets(const TableSpec &t, uint32_t group,
                       OwnedArray<int64_t> &out, bool &unknown) const;
    void table_shape(const TableSpec &t, TableShape &out) const;
    uint32_t table_length(const TableSpec &t) const;
    void vtt_of(sema::Class k, VttLayout &out) const;
    /* the index in class k's VTT of the sub-VTT of its base of class b at
       offset */
    uint32_t sub_vtt_index(sema::Class k, sema::Class b, uint64_t offset) const;
    void vcall_functions(sema::Class v, OwnedArray<VcallEntry> &out) const;
    /* slot i of group g, a virtual base's own table (offset 0 in it): the
       virtual base's own function there, and where the vcall offset a
       virtual thunk reads is (bytes from the address point, 0: the slot
       needs none, its function is the virtual base's own) */
    EntityIndex virtual_slot_own(const VtableGroup &g, uint32_t i) const;
    /* table_class: the class whose table it is, none for the thunks a
       function defines for any table */
    int64_t vcall_offset_offset(const VtableGroup &g, uint32_t i,
                                Optional<sema::Class> table_class = {}) const;
    Optional<sema::Class> primary_virtual_class(sema::Class k) const;
    /* [abi:vtable-components]: where class k's virtual table has virtual
       base v's offset, in pointers before the address point; 0 if v has
       none */
    uint32_t vbase_offset_index(sema::Class k, sema::Class v) const;
    /* the offset of the subobject of class f in the table's class k (the
       table's coordinates); false if not found once */
    bool subobject_location(const TableSpec &t, sema::Class f,
                            int64_t &out) const;

  private:
    const SemanticAnalysis &analysis;
    const Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    void vtt_tables(VttLayout &out, sema::Class b, uint64_t at,
                    bool is_virtual) const;
    void vtt_pointer(VttLayout &out, uint64_t at, uint32_t table) const;
    void vtt_secondary_pointers(VttLayout &out, sema::Class b, uint64_t at,
                                bool morally_virtual, uint32_t table,
                                OwnedArray<sema::Class> &seen) const;
    /* whether e is not in seen yet, which it then is */
    static bool first_time(OwnedArray<sema::Class> &seen, sema::Class e)
    {
        for (sema::Class s : seen)
            if (s == e)
                return false;
        seen.append(e);
        return true;
    }
    void vtt_virtual(VttLayout &out, sema::Class b,
                     OwnedArray<sema::Class> &seen) const;
};

} // namespace cplusplus

#endif
