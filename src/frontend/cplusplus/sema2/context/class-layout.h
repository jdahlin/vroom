/*
 * class-layout.h: [abi:class-types]: laying out one class once it is
 * complete.  Where a component goes depends on every component placed
 * before it (the data size so far, the empty subobjects already at each
 * offset), which this operation holds while it runs; what it decides is
 * recorded through the class, its bases and its data members
 * (context/class.cpp) and read through the model.  What the target
 * decides (a pointer's and each fundamental type's size and alignment)
 * comes from the context.
 */
#pragma once

#include "context.h"
#include "../model/index-set.h"

namespace cplusplus::sema2
{

/* [abi:class-types] I: the primary base class of `c`, whose virtual table
   pointer `c` shares (its direct and virtual bases are known) */
struct PrimaryBase {
    Class base;
    bool virtual_ = false;
};
Optional<PrimaryBase> primary_base_of(Class c, uint64_t pointer_size);

/* [abi:vtable-components]: how many function slots a class's virtual table
   has, and its virtual destructor's first */
struct VtableSlots {
    uint32_t functions = 0;
    Optional<uint32_t> destructor;
};
/* gives the virtual functions of `defined`, laid out, their slots: its
   primary base's first, then one for each function that overrides none of
   those, or whose result needs an adjustment to be theirs */
VtableSlots assign_vtable_slots(Context &context, Class defined);

/* subobjects of an array's elements: `count` of them, `stride` apart */
struct Repeated {
    uint64_t count = 1;
    uint64_t stride = 0;
};

class ClassLayout
{
  public:
    ClassLayout(Context &context, Class c);
    /* lays `c` out and records it; records nothing (its size stays 0, the
       model's "not laid out") for what the model does not lay out yet */
    void run();

  private:
    /* [abi:class-types]: an empty class subobject and its offset in `c`:
       no two of one type may share an offset; `count` of them `stride`
       apart in an array's elements */
    struct EmptySubobject {
        Class type;
        uint64_t offset = 0;
        uint64_t count = 1;
        uint64_t stride = 0;
    };
    /* [abi:class-types] III: a virtual base class that is the primary
       base of a base class subobject (an indirect primary base) lies at
       the start of that subobject: `offset` within `c`'s non-virtual part
       or, when given, within the virtual base `anchor`; `direct` is the
       direct base class of `c` it comes with (none: `c`'s own) */
    struct IndirectPrimary {
        Class of;
        Optional<Class> anchor;
        Optional<Class> direct;
        uint64_t offset = 0;
    };
    void place_vptr();
    bool place_bases();
    /* a base class subobject, placed: `base` its record, direct or one of
       the class's virtual bases */
    bool place_base(BaseClass base);
    bool place_sharing(BaseClass base);
    bool place_virtual_bases();
    void find_indirect_primaries(Class of, Optional<Class> anchor,
                                 Optional<Class> direct, uint64_t offset);
    /* the virtual base `v` is at `at`: so are the indirect primary bases
       in it */
    void place_with(Class v, uint64_t at);
    /* the indirect primary bases that come with `v`, at `at` within the
       base being placed */
    void gather_shared(Class v, uint64_t at);
    bool is_placed(Class v) const;
    bool place_members();
    uint32_t limited(uint32_t wanted) const;
    ObjectLayout member_layout(DataMember member, ObjectLayout natural) const
    {
        return member_layout_of(context, c, member, natural);
    }

  public:
    /* ... of a member of `of` */
    static ObjectLayout member_layout_of(const Context &context, Class of,
                                         DataMember member,
                                         ObjectLayout natural);

  private:
    bool place_member(DataMember member);
    void place_overlapping(DataMember member, ObjectLayout layout);
    /* a bit-field to place: what its type and its attributes ask */
    struct BitField {
        ObjectLayout natural;
        uint32_t asked = 0;
        uint32_t width = 0;
        bool packed = false;
        bool named = false;
    };
    bool place_unnamed(Optional<UnnamedBitFieldIndex> &cursor,
                       Optional<DataMember> member);
    uint64_t place_bits(const BitField &field);
    uint64_t place_wide_bits(uint32_t width);
    void place_bit_field(DataMember member, ObjectLayout natural);
    void finalize();
    /* the first offset from `start`, stepping by `step`, where a
       component of class `type` (`count` of them, `stride` apart: an
       array's elements) makes no conflict */
    uint64_t free_offset(Class type, uint64_t start, uint64_t step,
                         uint64_t count, uint64_t stride, bool complete);
    /* (`complete`: a member's object, which has its virtual bases; not a
       base class subobject) */
    /* `placed`, or one of its repetitions, is at `at` */
    static bool is_at(const EmptySubobject &placed, uint64_t at);
    bool conflicts(Class type, uint64_t at, bool complete) const;
    /* ([impl.clang]: past the size of the largest empty subobject of `c`, only
       those of an empty base or of a potentially-overlapping member,
       `anywhere`) */
    void record_empty(Class type, uint64_t at, bool complete, bool anywhere,
                      Repeated repeated = {});
    uint32_t largest_empty_subobject() const;
    uint64_t data_bytes() const
    {
        return (data_bits + 7) / 8;
    }

    Context &context;
    Class c;
    bool union_;
    /* dsize(C) so far, in bits (a bit-field ends within a byte) */
    uint64_t data_bits = 0;
    /* sizeof(C) so far: an empty base placed past dsize(C) grows it alone */
    uint64_t size = 0;
    /* the end of the potentially-overlapping members with their tail
       padding, which others may use but sizeof(C) covers */
    uint64_t padded_size = 0;
    uint32_t alignment = 1;
    /* ... without the class's own alignment-specifiers */
    uint32_t natural_alignment = 1;
    /* a subobject is aligned to `needed` */
    void align_to(uint32_t needed)
    {
        alignment = std::max(alignment, needed);
        natural_alignment = std::max(natural_alignment, needed);
    }
    /* nvsize(C) and nvalign(C), once the virtual bases are next */
    uint64_t nonvirtual_size = 0;
    uint32_t nonvirtual_alignment = 1;
    OwnedArray<IndirectPrimary> primaries;
    OwnedArray<Class> visited, placed_bases;
    /* the indirect primary bases placed with the base class being
       placed, at their offsets in it: [impl.clang] their empty subobjects
       count as its own */
    struct Shared {
        Class type;
        uint64_t offset = 0;
    };
    OwnedArray<Shared> shared_primaries;
    bool pod;
    /* (more empty subobjects than this, an array's counted as one: not laid
       out yet) */
    static constexpr uint32_t empty_limit = 4096;
    bool too_many = false;
    /* the largest offset of an empty subobject recorded */
    uint64_t last = 0;
    /* the size of the largest empty class subobject of `c`, 0 of none */
    uint32_t largest = 0;
    OwnedArray<EmptySubobject> empty;
};

/*
 * [abi:class-types] as Microsoft's compiler lays a class out (clang's
 * MicrosoftRecordLayoutBuilder, but for empty_member): the non-virtual bases
 * that begin with a virtual function table pointer, the other ones, the data
 * members; then the pointer to a virtual base table of its own put after the
 * last non-virtual base, and one to a virtual function table before them all;
 * then the virtual bases.  No base's tail padding is reused, an empty base
 * takes no bytes, and bit-fields share a unit only with ones whose type has
 * the same size.
 */
class MicrosoftClassLayout
{
  public:
    MicrosoftClassLayout(Context &context, Class c);
    /* as ClassLayout::run */
    void run();

  private:
    /* a component's size and the alignment it is placed at */
    struct Component {
        uint64_t size = 0;
        uint32_t alignment = 1;
    };
    /* a bit-field to place */
    struct BitField {
        Component type;
        uint32_t width = 0;
    };
    /* where a bit-field's bits are: its unit's offset and the first bit */
    struct Placed {
        uint64_t unit = 0;
        uint8_t shift = 0;
    };
    bool place_bases();
    void place_base(BaseClass base);
    bool place_members();
    bool place_unnamed(Optional<UnnamedBitFieldIndex> &cursor,
                       Optional<DataMember> member);
    bool place_member(DataMember member);
    uint64_t member_offset(const Component &wanted);
    /* [dcl.attr.nouniqueaddr], [impl.clang]: an empty member that may share its
       place, or the class refused */
    bool empty_member(DataMember member, Class type, uint32_t wanted);
    bool not_shared(Location at);
    /* `type` or the class of a subobject of it, in `seen` from now on, is
       among `classes` */
    static bool holds(Class type, const IndexSet<DeclarationIndex> &classes,
                      IndexSet<DeclarationIndex> &seen);
    Optional<BitField> bit_field(Type type, uint32_t width, uint32_t asked,
                                 bool packed);
    Placed place_bit_field(const BitField &field);
    void end_unit(const BitField &field);
    uint32_t capped(uint32_t wanted) const;
    bool own_function_table_pointer() const;
    /* the two pointers of its own, and the room they need among what was
       placed */
    void place_pointers();
    /* the bases at `site` or later and the members go `by` further on */
    void move(uint64_t site, uint64_t by);
    void place_virtual_bases();
    /* the virtual bases that need a vtordisp */
    void displaced_bases(IndexSet<DeclarationIndex> &out) const;
    void finalize();

    Context &context;
    Class c;
    bool union_;
    /* __declspec(empty_bases) */
    bool overlaps_empty_bases;
    /* #pragma pack's limit, 1 of a packed class; 0 is none */
    uint32_t limit = 0;
    uint64_t size = 0;
    /* `size` without an empty potentially-overlapping member past it */
    uint64_t data_size = 0;
    uint32_t alignment = 1;
    uint32_t required = 1;
    uint64_t nonvirtual_size = 0;
    bool ends_with_empty = false;
    bool leads_with_empty = false;
    bool leading_table_pointer = false;
    uint64_t base_table_pointer = 0;
    /* the last member was a bit-field of a width, its unit's size and the
       bits left in it */
    bool in_unit = false;
    uint64_t unit_size = 0;
    uint64_t bits_left = 0;
    /* the base placed before the next one */
    Optional<Class> previous;
    /* the classes of the subobjects placed, but for those of empty
       potentially-overlapping members */
    IndexSet<DeclarationIndex> held;
    /* the empty classes of those members */
    IndexSet<DeclarationIndex> overlapping;
    /* where the first member that is no bit-field is */
    Optional<uint64_t> first_member;
    /* nothing but empty members was placed after it */
    bool only_empty = false;
    /* a bit-field was placed, or is in a base */
    bool after_bit_field = false;
};

} // namespace cplusplus::sema2
