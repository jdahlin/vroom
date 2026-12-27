/*
 * vtable-layout.h: [abi:vtable]: the virtual table group of a class, its
 * construction virtual tables and its VTT, as lists of components: what
 * each entry holds, not its bytes or symbols (virtual-tables.cpp).  Every
 * offset is computed from the classes' layouts when it is asked for.
 *
 * The procedure is clang's (VTableBuilder.cpp, VTTBuilder.cpp), whose
 * tables the ABI's rules determine but for the unused entries of
 * construction virtual tables.
 */
#pragma once

#include "../context/context.h"
#include "../context/overriders.h"

namespace cplusplus::sema2
{

/* [abi:mangling-special-thunks]: what a thunk adds to `this`, and to the
   result: a constant, then (`..._entry` not 0) what the virtual table
   holds at that offset from its address point, a vcall or vbase offset */
struct Thunk {
    int64_t this_constant = 0;
    int64_t this_entry = 0;
    int64_t result_constant = 0;
    int64_t result_entry = 0;
    bool adjusts_this() const
    {
        return this_constant || this_entry;
    }
    bool adjusts_result() const
    {
        return result_constant || result_entry;
    }
    bool any() const
    {
        return adjusts_this() || adjusts_result();
    }
    bool operator==(const Thunk &) const = default;
};

/* [abi:vtable-components] */
struct VtableComponent {
    enum class Kind : uint8_t {
        /* a vcall offset, a vbase offset or the offset to top */
        Offset,
        Typeinfo,
        Function,
        /* a destructor's two: the class's own destructor (`function` none:
           the implicit one of `of`) */
        CompleteDestructor,
        DeletingDestructor,
        /* never called: a null pointer (clang's) */
        Unused,
    };
    Kind kind{};
    int64_t offset = 0;
    Optional<Function> function;
    Optional<Class> of;
    Thunk thunk;
};

/* where the virtual table pointer of the base class subobject of class
   `of`, at `offset` in the object the table was laid out for, points: the
   component at `index` */
struct AddressPoint {
    Class of;
    uint64_t offset = 0;
    uint32_t index = 0;
};

/* the virtual tables of class `of`, as a complete object or (a
   construction virtual table group, [abi:vtable-ctor]) as the base class
   subobject at `at` of an object of class `within`; `word`: the bytes of an
   entry, the target's pointer's */
struct VtableRequest {
    Class of;
    Class within;
    uint32_t word;
    uint64_t at = 0;
    bool is_virtual = false;
    bool construction() const
    {
        return Declaration(of) != Declaration(within);
    }
};

class VtableLayout
{
  public:
    explicit VtableLayout(const VtableRequest &asked);
    uint32_t address_point(Class of, uint64_t offset) const;

    OwnedArray<VtableComponent> components;
    OwnedArray<AddressPoint> points;
    /* [impl.clang]: the class's functions that a function of its virtual
       primary base has a thunk to, though no table of its own does */
    OwnedArray<VtableComponent> beside;

  private:
    struct Occupant {
        bool given = false;
        VirtualMember member;
        /* [impl.clang]: an overrider in this very class of a function of
           its virtual primary base: called through a virtual thunk, in
           case the class is a base where the two are apart */
        Thunk through_primary;
    };
    int64_t offset_of(const SubobjectPlace &place) const;
    void primary_and_secondary(const SubobjectPlace &base, bool virtually,
                               bool is_virtual);
    void secondary(const SubobjectPlace &base, bool virtually);
    void functions(const SubobjectPlace &base);
    void occupy(const SubobjectPlace &base, OwnedArray<Occupant> &slots);
    void add_beside(const VirtualMember &chosen, const Thunk &thunk);
    void find_primary_virtual_bases(const SubobjectPlace &base);
    void virtual_base_tables(Class of);
    bool is_used(const VirtualMember &chosen, const SubobjectPlace &holder,
                 const SubobjectPlace &first) const;
    Thunk this_adjustment(const VirtualMember &overridden,
                          const VirtualMember &chosen) const;

    VtableRequest asked;
    OwnedArray<Class> primary_virtual, visited;
};

/* [abi:vtable-components]: where the virtual table of a class holds the
   offset of its virtual base `base` (in bytes from the address point, an
   entry `word` bytes) */
int64_t vbase_entry(Class of, Class base, uint32_t word);

/* [abi:vtable-ctor-vtt]: the VTT of a class: the virtual table pointers
   its base object constructors and destructors are given.  Each entry is
   an address point of the class's own virtual tables (table 0) or of a
   construction virtual table group */
struct VttEntry {
    uint32_t table = 0;
    AddressPoint point;
};
struct SubVtt {
    Class of;
    uint64_t offset = 0;
    uint32_t index = 0;
};
class VttLayout
{
  public:
    VttLayout(Class of, uint32_t word);
    /* the index of the sub-VTT of the base class subobject of class `base`
       at `offset`; of its virtual table pointer as a secondary one */
    Optional<uint32_t> sub_vtt(Class base, uint64_t offset) const;
    Optional<uint32_t> secondary_pointer(Class base, uint64_t offset) const;

    OwnedArray<VtableRequest> tables;
    OwnedArray<VttEntry> entries;

  private:
    void vtt(Class base, uint64_t offset, bool is_virtual);
    void secondary_pointers(Class base, uint64_t offset, bool virtually,
                            uint32_t table, OwnedArray<Class> &seen);
    void virtual_vtts(Class base, OwnedArray<Class> &seen);
    void pointer(Class base, uint64_t offset, uint32_t table);

    Class whole;
    uint32_t word;
    OwnedArray<SubVtt> subs;
    struct Secondary {
        Class of;
        uint64_t offset = 0;
        uint32_t index = 0;
    };
    OwnedArray<Secondary> secondaries;
};

} // namespace cplusplus::sema2
