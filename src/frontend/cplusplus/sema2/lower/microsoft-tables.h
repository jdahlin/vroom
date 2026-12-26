/*
 * microsoft-tables.h: the virtual function tables (vftables) and virtual
 * base tables (vbtables) of Microsoft's C++ ABI: which table pointers an
 * object has, what the table each points to holds, and where a virtual
 * function is called through.  What each holds, not its bytes or symbols
 * (microsoft-virtual-tables.cpp); vtable-layout.h is the Itanium C++ ABI's.
 *
 * Microsoft documents none of it: the rules are clang's (VTableBuilder.cpp),
 * compared with cl.exe's tables.
 */
#pragma once

#include "../context/context.h"
#include "../context/overriders.h"
#include "frontend/cplusplus/hash-table.h"

namespace cplusplus::sema2
{

/* a list of classes that shares its beginning with others: its last step
   (0: an empty one) */
struct ClassSteps {
    uint32_t last = 0;
};

/* a pointer to a table in an object of a class */
struct TablePointer {
    /* the class whose layout has the pointer, and the most derived one that
       shares it from its own beginning */
    Class introducer;
    Class holder;
    /* where the introducer's subobject is: in that virtual base, or in the
       object itself */
    Optional<Class> in;
    uint64_t within = 0;
    /* the virtual bases it is in, the innermost first */
    ClassSteps virtual_bases;
    /* the bases that tell its table from the class's others in the table's
       name, and the one that is added if they do not */
    ClassSteps named;
    Optional<Class> next_named;
    SubobjectPlace place() const
    {
        return {.of = introducer, .in = in, .within = within};
    }
};

/* what a thunk does to `this` and to the result: `this` less the vtordisp
   at `displacement` from it (none: 0); then (`base_table` not 0) to the
   virtual base at `base_entry` of the vbtable whose pointer is `base_table`
   bytes before; then the constant.  The result to the virtual base of entry
   `result_index` of the vbtable its pointer at `result_table` points to,
   then the constant */
struct MicrosoftThunk {
    int64_t this_constant = 0;
    int32_t displacement = 0;
    int32_t base_table = 0;
    int32_t base_entry = 0;
    int64_t result_constant = 0;
    uint32_t result_table = 0;
    uint32_t result_index = 0;
    bool adjusts_result() const
    {
        return result_constant || result_index;
    }
    bool operator==(const MicrosoftThunk &) const = default;
};

struct FunctionTableEntry {
    /* the final overrider (`function` none: the implicit destructor of its
       class) */
    VirtualMember overrider;
    MicrosoftThunk thunk;
    /* the function whose type the thunk has in its name: one that returns
       something else than the overrider */
    Optional<Function> covariant_of;
    bool through_thunk() const
    {
        return covariant_of || !(thunk == MicrosoftThunk{});
    }
};

/* where a virtual function is called through: the entry `index` of the
   table that the pointer at `within`, in the virtual base `in` or in the
   object, points to */
struct VirtualSlot {
    Optional<Class> in;
    uint64_t within = 0;
    uint32_t index = 0;
};

/* [msvc.table]: a base class in a hierarchy: where it is in the object, and
   the BaseFlag bits */
struct MicrosoftBase {
    int32_t within = 0;
    /* the vbtable's pointer in the object, and the place in the vbtable of
       the virtual base it is in */
    int32_t table_pointer = -1;
    int32_t table_entry = 0;
    uint32_t flags = 0;
    bool operator==(const MicrosoftBase &) const = default;
};

class MicrosoftTables
{
  public:
    /* the pointers of an object of class `c` to vftables, and to vbtables */
    void function_tables(Class c, OwnedArray<TablePointer> &out);
    void base_tables(Class c, OwnedArray<TablePointer> &out);
    /* the classes of a list, the first first */
    void classes(ClassSteps list, OwnedArray<Class> &out) const;
    /* the entries of the table a pointer of `c` points to.  False: the
       bases override its functions with results of several classes, none
       of which has all */
    bool entries(Class c, const TablePointer &pointer,
                 OwnedArray<FunctionTableEntry> &out);
    /* the entry of a vbtable of `c` for its virtual base `base` */
    static uint32_t base_index(Class c, Class base);
    /* where the function, or (none) the destructor, of class `c` is; none
       where entries() has no table for it */
    Optional<VirtualSlot> slot(Class c, Optional<Function> function);

  private:
    /* pointers to vftables or to vbtables: those of the classes asked for,
       each a run of `pointers` */
    struct Known {
        struct Run {
            uint32_t first = 0, count = 0;
        };
        bool of_bases = false;
        OwnedArray<TablePointer> pointers;
        unordered_map<uint32_t, Run> runs;
    };
    struct Step {
        Class of;
        ClassSteps before;
    };
    class Builder;

    void pointers_of(Class c, Known &known, OwnedArray<TablePointer> &out);
    void find_pointers(Class c, Known &known, OwnedArray<TablePointer> &out);
    bool name_apart(OwnedArray<TablePointer> &pointers);
    void append(ClassSteps &list, Class c);
    bool same(ClassSteps a, ClassSteps b) const;

    OwnedArray<Step> steps;
    Known functions, bases{.of_bases = true};
    /* by the index of the function or, of an implicit destructor, of its
       class */
    unordered_map<uint32_t, VirtualSlot> slots;
};

/* one of a class's base classes, or itself */
struct HierarchyEntry {
    /* its flags */
    static constexpr uint32_t is_private = 4;
    static constexpr uint32_t private_on_path = 1 | 8;
    static constexpr uint32_t is_ambiguous = 2;
    static constexpr uint32_t is_virtual = 16;
    static constexpr uint32_t has_hierarchy = 64;
    Class of;
    Optional<Class> in;
    uint64_t within = 0;
    uint32_t flags = has_hierarchy;
    /* the entries of its bases, which follow it */
    uint32_t contained = 0;
    /* ... in an object of class `c` */
    MicrosoftBase where(Class c) const
    {
        MicrosoftBase out{.within = static_cast<int32_t>(within),
                          .flags = flags};
        if (in) {
            out.table_pointer = static_cast<int32_t>(c.base_table_pointer());
            out.table_entry =
                static_cast<int32_t>(4 * MicrosoftTables::base_index(c, *in));
        }
        return out;
    }
};

/* `c` and its base classes, each before its own */
void class_hierarchy(Class c, OwnedArray<HierarchyEntry> &out);

} // namespace cplusplus::sema2
