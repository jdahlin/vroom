/*
 * layout.cpp: [abi:class-types] the layout of a class: the offset of each
 * base class subobject and non-static data member, and the class's size,
 * data size and alignment (doc/PLAN-cxx-sema.md, S4).
 *
 * The class rules ([class.mem], [class.derived], [class.bit]) declare the
 * bases and members and say what each is; no offset is known until the
 * closing }, where the class is complete and itanium_class_layout runs the
 * ABI's procedure over them in order.  The procedure has four parts, and
 * the functions below are named after them:
 *
 *     I    Initialization: a dynamic class's primary base, or its virtual
 *          table pointer at offset 0
 *     II   Allocation of members other than virtual bases: the primary
 *          base, the other non-virtual bases in declaration order, then
 *          the non-static data members and unnamed bit-fields
 *     III  Virtual base allocation
 *     IV   Finalization: the size rounded up to the alignment
 *
 * A class reaches this file only with rules analysis has.  A
 * virtual function declared after the data members moves every one of
 * them (I's virtual table pointer), which is why the layout is not made
 * member by member.
 *
 * The ABI's prose is cited by section and said in our own words
 * (vtest check spec-refs); -fcxx-dump=layout-claims writes what this
 * file concluded and vtest suite cxx-sema compares it with clang's
 * -fdump-record-layouts.
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

namespace
{

uint64_t align_up(uint64_t n, uint64_t alignment)
{
    if (!alignment)
        return n;
    return (n + alignment - 1) / alignment * alignment;
}

/* the class a base class subobject or a data member is an object of,
   through any array bounds; none for a member that is no class object */
Optional<sema::Class> class_of_component(const Entity &m)
{
    const SemanticAnalysis &a = sema::current_analysis();
    QualifiedType t = m.type;
    while (a.type_table[t.unqualified()].kind == Type::Kind::Array)
        t = a.type_table[t.unqualified()].operand;
    if (a.type_table[t.unqualified()].kind != Type::Kind::ClassType)
        return {};
    return a.as_class(t);
}

/*
 * [dcl.attr.nouniqueaddr]/2: a member declared [[no_unique_address]]
 * "may have the same address as another non-static data member"
 * ([intro.object]/7: potentially-overlapping); [impl.clang] one of class
 * type only, an array's elements are laid out as any member's.
 */
bool potentially_overlapping_class(const Entity &m)
{
    const SemanticAnalysis &a = sema::current_analysis();
    return m.no_unique_address &&
           a.type_table[m.type.unqualified()].kind == Type::Kind::ClassType;
}

/*
 * [abi:definitions]: an empty class has no non-static data members (an
 * unnamed bit-field of width zero is none), and only empty base classes.
 * A base class that is not empty is among the class's members
 * (entity::base_subobject).
 */
bool empty_class(sema::Class c)
{
    const SemanticAnalysis &a = sema::current_analysis();
    const Entity &x = a.entity_table[c];
    /* "no virtual functions": a dynamic class has its virtual table
       pointer */
    if (x.details().dynamic)
        return false;
    for (sema::Field member_index : a.members_of(x)) {
        const Entity &m = a.entity_table[member_index];
        if (m.bit_field && !m.details().bit_width)
            continue;
        if (m.base_subobject && empty_class(class_of_component(m).value()))
            continue;
        /* [impl.clang] [dcl.attr.nouniqueaddr]: a potentially-overlapping
           member of an empty class's type takes no bytes of its own */
        if (m.no_unique_address && potentially_overlapping_class(m) &&
            empty_class(class_of_component(m).value()))
            continue;
        return false;
    }
    return true;
}

/*
 * [abi:pod]: a class that is a POD for the purpose of layout, whose tail
 * padding a derived class does not reuse.  C++03's POD class is an
 * aggregate (no user-declared constructors, no private or protected
 * non-static data members, no base classes, no virtual functions) without
 * a user-declared copy assignment operator or destructor whose non-static
 * data members are PODs (no reference).
 * [class.bit]/2: "Unnamed bit-fields are not members".
 */
/* [impl.clang] a special member that is implicit, or deleted or defaulted on
   its first declaration, is no user-declared one here (clang's isPOD:
   class Friend { Friend() = default; } has data size 1) */
static bool keeps_pod(EntityIndex f)
{
    const SemanticAnalysis &a = sema::current_analysis();
    const Entity &x = a.entity_table[f];
    return x.implicit || x.deleted || a.function_of(f).defaulted_as_declared();
}

bool pod_for_layout(sema::Class c)
{
    const SemanticAnalysis &a = sema::current_analysis();
    const Entity &x = a.entity_table[c];
    if ((x.details().destructor && !keeps_pod(x.details().destructor)) ||
        x.details().base_count || a.user_provided_copy_assignment(c) ||
        x.details().dynamic)
        return false;
    /* a constructor template is a user-declared constructor (unless deleted
       on its first declaration, as the constructors) */
    if (a.has_user_constructor_template(c))
        return false;
    for (sema::Function k : a.constructors_of(x))
        if (!keeps_pod(k))
            return false;
    for (sema::Field member_index : a.members_of(x)) {
        const Entity &m = a.entity_table[member_index];
        if (m.bit_field && !m.name)
            continue;
        /* [impl.clang] a default member initializer (no aggregate in
           C++11, so no C++03 POD) */
        if (m.access != Access::Public || m.details().default_initializer)
            return false;
        /* C++03 clause 9 paragraph 4: a POD-struct has no "non-static data members of
           type ... reference" */
        Type::Kind kind = a.type_table[m.type.unqualified()].kind;
        if (kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference)
            return false;
        Optional<sema::Class> of = class_of_component(m);
        if (of && !pod_for_layout(of.value()))
            return false;
    }
    return true;
}

/* an empty subobject placed in the class being laid out: its class and
   offset ([abi:class-types] II's component type conflicts) */
struct EmptySubobject {
    sema::Class of;
    uint64_t offset;
};

/* the most elements of an array member whose empty subobjects are
   recorded; a larger array of classes with empty subobjects has no layout
   here */
constexpr uint64_t most_recorded_elements = 4096;

/* [abi:general]: the quantities of class C while its components are
   allocated */
class ClassLayout
{
  public:
    ClassLayout(SemanticAnalysis &analysis, sema::Class c)
        : analysis(analysis), table(analysis.entity_table), c(c)
    {
    }

    const char *initialization();
    const char *allocation_of_members();
    const char *virtual_base_allocation();
    /* [abi:class-types] III: a virtual base that is the primary base of a
       base class subobject (an indirect primary base), at the offset of
       that subobject: within c (anchor 0) or within virtual base anchor */
    struct PrimaryClaim {
        sema::Class virtual_class;
        Optional<sema::Class> anchor;
        uint64_t offset;
    };
    void indirect_primary_bases(sema::Class of, Optional<sema::Class> anchor,
                                uint64_t offset,
                                OwnedArray<PrimaryClaim> &claims,
                                OwnedArray<sema::Class> &visited) const;
    const char *finalization();
    bool zero_size_members_only(const Entity &x) const;

  private:
    SemanticAnalysis &analysis;
    Entities &table;
    sema::Class c;
    /* sizeof(C) and align(C) so far, in bytes */
    uint64_t size = 0;
    uint32_t alignment = 1;
    /* dsize(C) so far, in bits: the bits its last byte has left after a
       bit-field are the next bit-field's */
    uint64_t data_bits = 0;

    uint64_t data_size() const
    {
        return align_up(data_bits, 8) / 8;
    }
    void raise_alignment(uint64_t to)
    {
        if (to > alignment)
            alignment = static_cast<uint32_t>(to);
    }
    void raise_size(uint64_t to)
    {
        common::keep_max(size, to);
    }
    /* [abi:class-types] II: the empty subobjects allocated so far */
    OwnedArray<EmptySubobject> empty_subobjects;
    /* III: the indirect primary bases allocated with the virtual base
       base() places now, at their offsets in it ([impl.clang] whose empty
       subobjects count as the base's: BaseSubobjectInfo's
       PrimaryVirtualBaseInfo) */
    OwnedArray<EmptySubobject> placed_with_base;
    bool conflicts_with_placed(sema::Class of, uint64_t at)
    {
        bool found = conflicts(of, at, false);
        for (const EmptySubobject &k : placed_with_base)
            found = found || conflicts(k.of, at + k.offset, false);
        return found;
    }
    /* set when a component has more empty subobjects than are recorded */
    bool too_many = false;

    /* whether class `of` or any of its subobjects is an empty class */
    bool has_empty_subobject(sema::Class of, bool complete) const
    {
        if (empty_class(of))
            return true;
        const Entity &x = table[of];
        for (sema::Base base : analysis.bases_of(x)) {
            const Entity &b = table[base];
            if (b.virtual_base)
                continue;
            if (has_empty_subobject(class_of_component(b).value(), false))
                return true;
        }
        for (uint32_t i = 0; complete && i < x.details().virtual_base_count;
             i++) {
            const Entity &b = table[analysis.class_virtual_bases
                                        [x.details().first_virtual_base + i]];
            if (has_empty_subobject(class_of_component(b).value(), false))
                return true;
        }
        for (sema::Field member : analysis.members_of(x)) {
            const Entity &m = table[member];
            Optional<sema::Class> inner = class_of_component(m);
            if (!inner || m.base_subobject)
                continue;
            if (has_empty_subobject(inner.value(), true))
                return true;
        }
        return false;
    }

    /* f(class, offset) for every subobject of class `of` at `at`, itself
       included, while it returns true */
    template <typename F>
    bool each_subobject(sema::Class of, uint64_t at, bool complete, F &&f);
    /* the objects of class `of` a member of that class type (or an array
       of them) is, at most most_recorded_elements (too_many past it) */
    uint64_t elements(const Entity &m, sema::Class of)
    {
        uint64_t element = table[of].object_size();
        uint64_t count = 1;
        if (element)
            count = analysis.size_of_type(m.type) / element;
        if (count > most_recorded_elements) {
            too_many = true;
            count = most_recorded_elements;
        }
        return count;
    }
    bool conflicts(sema::Class of, uint64_t at, bool complete);
    void record(sema::Class of, uint64_t at, bool complete);
    bool elements_conflict(sema::Class of, uint64_t at, uint64_t element,
                           uint64_t count)
    {
        for (uint64_t k = 0; k < count; k++)
            if (conflicts(of, at + k * element, true))
                return true;
        return false;
    }
    const char *base(Entity &b);
    void bit_field(Entity &m, bool packed = false);
    const char *data_member(Entity &m);
    void potentially_overlapping_member(Entity &m, sema::Class of,
                                        uint64_t member_alignment);
};

/*
 * Every subobject of a component of class type `of` placed at `at`: the
 * component, its bases and its members of class type (each element of an
 * array of them), at their offsets in it, and when the component is a
 * complete object (a member, not a base) its virtual bases.  Returns false
 * when f does.
 */
template <typename F>
bool ClassLayout::each_subobject(sema::Class of, uint64_t at, bool complete,
                                 F &&f)
{
    if (!f(of, at))
        return false;
    const Entity &x = table[of];
    for (sema::Base base_index : analysis.bases_of(x)) {
        const Entity &b = table[base_index];
        /* a virtual base is placed by the most derived class (III) */
        if (b.virtual_base)
            continue;
        if (!each_subobject(class_of_component(b).value(),
                            at + b.details().offset, false, f))
            return false;
    }
    /* a complete object (a member's) has its virtual bases too */
    for (uint32_t i = 0; complete && i < x.details().virtual_base_count; i++) {
        const Entity &b =
            table[analysis
                      .class_virtual_bases[x.details().first_virtual_base + i]];
        if (!each_subobject(class_of_component(b).value(),
                            at + b.details().offset, false, f))
            return false;
    }
    for (sema::Field member_index : analysis.members_of(x)) {
        const Entity &m = table[member_index];
        Optional<sema::Class> found = class_of_component(m);
        if (!found || m.base_subobject ||
            !has_empty_subobject(found.value(), true))
            continue;
        const sema::Class inner = found.value();
        uint64_t element = table[inner].object_size();
        uint64_t count = elements(m, inner);
        for (uint64_t k = 0; k < count; k++)
            if (!each_subobject(inner, at + m.details().offset + k * element,
                                true, f))
                return false;
    }
    return true;
}

/*
 * [abi:class-types] II: a component "conflicts" when one of its empty
 * subobjects would be at the offset of an empty subobject of the same
 * type already allocated: [intro.object]/9, two distinct objects of the
 * same type have distinct addresses.  A subobject that is not empty
 * occupies bytes no other component of the class shares.
 */
bool ClassLayout::conflicts(sema::Class of, uint64_t at, bool complete)
{
    bool found = false;
    each_subobject(of, at, complete, [&](sema::Class d, uint64_t offset) {
        if (!empty_class(d))
            return true;
        for (auto &empty_subobject : empty_subobjects)
            if (empty_subobject.of == d && empty_subobject.offset == offset) {
                found = true;
                return false;
            }
        return true;
    });
    return found;
}

/* the empty subobjects of a component placed at `at` */
void ClassLayout::record(sema::Class of, uint64_t at, bool complete)
{
    each_subobject(of, at, complete, [&](sema::Class d, uint64_t offset) {
        if (empty_class(d))
            empty_subobjects.append(EmptySubobject{.of = d, .offset = offset});
        return true;
    });
}

/*
 * [abi:class-types] I: sizeof(C) and dsize(C) start at zero, align(C) at
 * one.  For a dynamic class this part chooses the primary base class (its
 * first dynamic base, which analysis takes only as the first base:
 * dynamic_class_record), allocated first by II at offset 0, or else
 * allocates the virtual table pointer at offset 0, the size and alignment
 * of a pointer.  A primary base may be a nearly empty virtual base.
 */
const char *ClassLayout::initialization()
{
    size = 0;
    alignment = 1;
    data_bits = 0;
    /* [dcl.align]: the class's own alignment-specifiers, before its
       bases and members (clang's) */
    if (table[c].details().requested_alignment)
        raise_alignment(table[c].details().requested_alignment);
    Optional<const DynamicClass &> d = analysis.dynamic_of(c);
    if (d && !d->primary_base) {
        uint64_t pointer = analysis.pointer_size();
        size = pointer;
        data_bits = pointer * 8;
        /* [ext.clang] #pragma pack caps the pointer's alignment */
        uint64_t cap = table[c].details().max_field_alignment;
        if (cap && pointer > cap)
            raise_alignment(cap);
        else
            raise_alignment(pointer);
    }
    return "";
}

/*
 * [impl.clang] where a derived class's data continues after a non-empty
 * base: its data size, or past an empty base of it moved beyond its data
 * (a conflict), as clang's NonVirtualSize (ItaniumRecordLayoutBuilder::
 * LayoutBase), which the ABI's dsize does not count.  A base with virtual
 * bases takes its nvsize, its virtual bases being the most derived
 * class's ([abi:class-types] III).
 */
static uint64_t nonvirtual_size(SemanticAnalysis &analysis, sema::Class of)
{
    const Entities &table = analysis.entity_table;
    const Entity &d = table[of];
    uint64_t end = d.details().data_size;
    if (d.details().virtual_base_count)
        end = d.details().nv_size;
    for (sema::Base base_index : analysis.bases_of(d)) {
        const Entity &b = table[base_index];
        if (b.virtual_base)
            continue;
        const sema::Class bc = class_of_component(b).value();
        uint64_t to = b.details().offset + table[bc].object_size();
        if (!empty_class(bc))
            to = b.details().offset + nonvirtual_size(analysis, bc);
        common::keep_max(end, to);
    }
    return end;
}

/*
 * [abi:class-types] II, a base class D: an empty one at offset 0, any
 * other at dsize(C) rounded up to nvalign(D), taking its data size (its
 * size for a POD for the purpose of layout, [abi:pod]).  When D conflicts
 * there (conflicts above), the offset moves by nvalign(D), an empty base's
 * starting again from dsize(C) rounded up; an empty base raises sizeof(C)
 * to cover it and leaves dsize(C) where it was.  A base with virtual
 * bases takes its nvsize and nvalign, its virtual bases being the most
 * derived class's (III).
 */
const char *ClassLayout::base(Entity &b)
{
    const sema::Class of = class_of_component(b).value();
    const Entity &d = table[of];
    uint64_t base_alignment = d.details().alignment;
    if (d.details().virtual_base_count)
        base_alignment = d.details().nv_alignment;
    /* [ext.clang] #pragma pack caps a base's alignment as a member's */
    if (table[c].details().max_field_alignment &&
        base_alignment > table[c].details().max_field_alignment)
        base_alignment = table[c].details().max_field_alignment;
    raise_alignment(base_alignment);
    bool empty = empty_class(of);
    uint64_t at = 0;
    if (!empty)
        at = align_up(data_size(), base_alignment);
    if (conflicts_with_placed(of, at)) {
        if (empty)
            at = align_up(data_size(), base_alignment);
        while (conflicts_with_placed(of, at))
            at += base_alignment;
    }
    table.set(b, &EntityDetails::offset, at);
    record(of, at, false);
    for (const EmptySubobject &k : placed_with_base)
        record(k.of, at + k.offset, false);
    if (empty) {
        raise_size(at + d.object_size());
    } else {
        data_bits = (at + nonvirtual_size(analysis, of)) * 8;
        raise_size(data_size());
    }
    if (too_many)
        return "class.derived";
    return "";
}

/*
 * [abi:class-types] II, a bit-field no wider than its type: allocated as
 * the C ABI does.  [impl.clang] that is clang's for aarch64 Linux
 * (ItaniumRecordLayoutBuilder::LayoutBitField with
 * useBitFieldTypeAlignment and useZeroLengthBitfieldAlignment): a
 * bit-field starts at the next bit unless it would cross a boundary of its
 * type's alignment, then at that boundary (a zero-width one always moves
 * to it); every bit-field, named or not, raises the class's alignment to
 * its type's.
 */
void ClassLayout::bit_field(Entity &m, bool packed)
{
    uint64_t unit = analysis.size_of_type(m.type) * 8;
    uint64_t type_alignment = analysis.alignment_of_type(m.type);
    /* [class.bit]/1's padding bits: a field wider than its type is laid out
       as clang does, in a unit of the largest power of two of bytes within
       its width (at most 16), which is its alignment */
    if (m.details().bit_width > unit) {
        uint64_t wide = 1;
        while (wide * 2 <= m.details().bit_width / 8 && wide < 16)
            wide *= 2;
        type_alignment = std::max(type_alignment, wide);
        unit = type_alignment * 8;
    }
    /* [ext:gnu_attributes] a packed bit-field (the field's or its class's
       attribute) starts at the next bit whatever its type's alignment and
       aligns the class to one byte only (clang's FieldPacked) */
    uint64_t class_alignment = type_alignment;
    if (packed)
        class_alignment = 1;
    /* [ext.clang] #pragma pack(n) caps the alignment a
       bit-field gives the class, and no padding is put before one to keep
       it within a unit of its type (clang's MaxFieldAlignment) */
    uint64_t cap = table[c].details().max_field_alignment;
    if (cap && cap < class_alignment)
        class_alignment = cap;
    uint64_t bit_alignment = type_alignment * 8;
    if (table[c].union_) {
        /* [class.union]/2: each member "as if it were the sole member of
           a non-union class": at offset 0, its bytes the union's data */
        table.set(m, &EntityDetails::offset, 0);
        table.set(m, &EntityDetails::bit_offset, 0);
        uint64_t bits = align_up(m.details().bit_width, 8);
        common::keep_max(data_bits, bits);
        raise_size(data_size());
        raise_alignment(class_alignment);
        return;
    }
    uint64_t at = data_bits;
    if (!packed && !cap &&
        (!m.details().bit_width ||
         (at % bit_alignment) + m.details().bit_width > unit))
        at = align_up(at, bit_alignment);
    table.set(m, &EntityDetails::offset, at / 8);
    table.set(m, &EntityDetails::bit_offset, at);
    data_bits = at + m.details().bit_width;
    raise_size(data_size());
    raise_alignment(class_alignment);
}

/*
 * [impl.clang] [abi:class-types] II, a member of class type `of` declared
 * [[no_unique_address]] ([dcl.attr.nouniqueaddr]): an empty class's takes
 * no bytes, so it starts at offset 0, moving (as an empty base does) to
 * dsize(C) rounded up and then by its alignment while an empty subobject
 * of the same type is there; it leaves dsize(C) where it was and raises
 * sizeof(C) to cover its byte.  Another class's takes its data size, not
 * its size: a later member may use its tail padding (a POD for the
 * purpose of layout, [abi:pod], has none, its data size being its size).
 */
void ClassLayout::potentially_overlapping_member(Entity &m, sema::Class of,
                                                 uint64_t member_alignment)
{
    if (empty_class(of)) {
        table.set(m, &EntityDetails::offset, 0);
        if (conflicts(of, 0, true)) {
            table.set(m, &EntityDetails::offset,
                      align_up(data_size(), member_alignment));
            while (conflicts(of, m.details().offset, true))
                table.edit(m).offset += member_alignment;
        }
        record(of, m.details().offset, true);
        raise_size(m.details().offset + table[of].object_size());
    } else {
        table.set(m, &EntityDetails::offset,
                  align_up(data_size(), member_alignment));
        while (conflicts(of, m.details().offset, true))
            table.edit(m).offset += member_alignment;
        record(of, m.details().offset, true);
        data_bits = (m.details().offset + table[of].details().data_size) * 8;
        raise_size(data_size());
    }
    raise_alignment(member_alignment);
}

/*
 * [abi:class-types] II, any other data member: at dsize(C) rounded up to
 * the member's alignment, taking its size.  [class.mem]/19 (Note):
 * "Non-static data members of a (non-union) class with the same access
 * control and non-zero size are allocated so that later members have
 * higher addresses within a class object."  [ext:gnu_attributes] aligned
 * raises a member's alignment; packed lowers it to one byte, which
 * aligned raises.
 */
const char *ClassLayout::data_member(Entity &m)
{
    uint64_t member_size = analysis.size_of_type(m.type);
    uint64_t member_alignment = analysis.alignment_of_type(m.type);
    Type::Kind kind = analysis.type_table[m.type.unqualified()].kind;
    if (kind == Type::Kind::LvalueReference ||
        kind == Type::Kind::RvalueReference) {
        /* [abi:class-types]: a member of reference type is laid out as a
           pointer (clang's and GCC's) */
        member_size = analysis.pointer_size();
        member_alignment = member_size;
    }
    /* [impl.clang] (since clang 16) a packed class does not pack a field
       whose class is no POD for the purpose of layout ([abi:pod]); GCC
       warns that it ignores packed there */
    /* (one whose class is packed itself stays packed: clang's
       non_pod_packed_packed::C, sizeof 7 with the member at 3) */
    if (m.gnu_flags.has(GnuFlag::Packed) &&
        table[c].gnu_flags.has(GnuFlag::Packed) &&
        /* (an array of such a class stays packed, and so does every field
           on Darwin, as in clang) */
        kind == Type::Kind::ClassType && !analysis.packs_non_pod_fields()) {
        Optional<sema::Class> of = class_of_component(m);
        if (of && !pod_for_layout(of.value())) {
            if (!table[of.value()].gnu_flags.has(GnuFlag::Packed))
                m.gnu_flags -= GnuFlag::Packed;
        }
    }
    if (m.gnu_flags.has(GnuFlag::Packed))
        member_alignment = 1;
    member_alignment =
        std::max<uint64_t>(m.details().alignment, member_alignment);
    /* [ext.clang] #pragma pack caps it, an aligned attribute's too: the
       member is kept as a packed one aligned to the cap */
    uint32_t cap = table[c].details().max_field_alignment;
    if (cap && member_alignment > cap) {
        member_alignment = cap;
        m.gnu_flags |= GnuFlag::Packed;
        table.set(m, &EntityDetails::alignment, 0);
        if (cap > 1)
            table.set(m, &EntityDetails::alignment, cap);
    }
    if (table[c].union_) {
        /* [class.union]/2: "The size of a union is sufficient to contain
           the largest of its non-static data members.  Each non-static
           data member is allocated as if it were the sole member of a
           non-union class." */
        table.set(m, &EntityDetails::offset, 0);
        if (member_size > data_size())
            data_bits = member_size * 8;
        else
            data_bits = data_size() * 8;
    } else {
        /* [abi:class-types] II: a member of class type (each element of
           an array of them) that conflicts moves by its alignment */
        Optional<sema::Class> of = class_of_component(m);
        if (potentially_overlapping_class(m)) {
            potentially_overlapping_member(m, of.value(), member_alignment);
            if (too_many)
                return "class.derived";
            return "";
        }
        uint64_t element = 0, count = 0;
        if (of && has_empty_subobject(of.value(), true)) {
            element = table[of.value()].object_size();
            count = elements(m, of.value());
        }
        table.set(m, &EntityDetails::offset,
                  align_up(data_size(), member_alignment));
        while (of && elements_conflict(of.value(), m.details().offset, element,
                                       count))
            table.edit(m).offset += member_alignment;
        for (uint64_t k = 0; of && k < count; k++)
            record(of.value(), m.details().offset + k * element, true);
        data_bits = (m.details().offset + member_size) * 8;
    }
    raise_size(data_size());
    raise_alignment(member_alignment);
    if (too_many)
        return "class.derived";
    return "";
}

/*
 * [abi:class-types] II: the components in order: the primary base (none
 * yet), the non-virtual direct bases in declaration order, then the
 * non-static data members and unnamed bit-fields in declaration order.
 * A base that is not empty is also among the class's members
 * (entity::base_subobject), where it is skipped.
 */
const char *ClassLayout::allocation_of_members()
{
    const Entity &x = table[c];
    /* [ext:gnu_attributes] a packed class's members have no padding; its
       non-virtual bases keep their alignment ([impl.clang] since clang 7,
       PR37275: "packed does not apply to base classes"); with a virtual
       base or a virtual table pointer, rules this does not follow yet */
    if (x.gnu_flags.has(GnuFlag::Packed) &&
        (x.details().virtual_base_count || x.details().dynamic))
        return "ext.gnu";
    /* [ext.clang] #pragma pack with virtual bases: rules this does not
       follow yet */
    if (x.details().max_field_alignment && x.details().virtual_base_count)
        return "cpp.pragma";
    /* [abi:class-types] II: the primary base (virtual or non-virtual) is
       allocated first, at offset 0 */
    Optional<const DynamicClass &> dyn = analysis.dynamic_of(c);
    if (dyn && dyn->primary_base) {
        const char *rule = base(table[dyn->primary_base]);
        if (rule[0])
            return rule;
    }
    for (sema::Base specifier : analysis.bases_of(x)) {
        Entity &b = table[specifier];
        if (b.virtual_base || (dyn && dyn->primary_base == specifier))
            continue;
        const char *rule = base(b);
        if (rule[0])
            return rule;
    }
    for (sema::Field member : analysis.members_of(x)) {
        Entity &m = table[member];
        if (m.base_subobject)
            continue;
        if (m.bit_field) {
            /* (a zero-width one under #pragma pack: not followed) */
            if (x.details().max_field_alignment && !m.details().bit_width)
                return "cpp.pragma";
            /* a packed bit-field starts at the next bit whatever its
               type's alignment */
            if ((m.gnu_flags | x.gnu_flags).has(GnuFlag::Packed)) {
                /* (a zero-width one aligns to its type: not followed) */
                if (!m.details().bit_width ||
                    m.details().bit_width > 8 * analysis.size_of_type(m.type))
                    return "ext.gnu";
                bit_field(m, true);
                continue;
            }
            bit_field(m);
            continue;
        }
        const char *rule = data_member(m);
        if (rule[0])
            return rule;
    }
    return "";
}

/*
 * [abi:class-types] III: the non-virtual part's size and alignment are
 * nvsize(C) and nvalign(C); then each virtual base, direct or indirect,
 * in inheritance graph order, is allocated as a non-virtual base is (II),
 * its offset that of the subobject in a complete object.  A virtual base
 * that is the primary base of the class or of its primary base chain (an
 * indirect primary base) was allocated with it by II, and is left out.
 */
/*
 * [abi:class-types] III: "allocate any direct or indirect virtual base
 * classes (except the primary base class or any indirect primary base
 * classes)": an indirect primary base is shared with the first base class
 * subobject, in a depth-first walk of the bases in declaration order (each
 * virtual base once), that has it as its primary base (clang's and GCC's
 * choice when several do).
 */
void ClassLayout::indirect_primary_bases(sema::Class of,
                                         Optional<sema::Class> anchor,
                                         uint64_t offset,
                                         OwnedArray<PrimaryClaim> &claims,
                                         OwnedArray<sema::Class> &visited) const
{
    Optional<const DynamicClass &> dyn = analysis.dynamic_of(of);
    if (dyn && dyn->primary_base && dyn->primary_is_virtual) {
        sema::Class p = analysis.base_class_of(dyn->primary_base);
        bool claimed = false;
        for (const PrimaryClaim &k : claims)
            claimed = claimed || k.virtual_class == p;
        if (!claimed)
            claims.append(PrimaryClaim{
                .virtual_class = p, .anchor = anchor, .offset = offset});
    }
    const Entity &x = table[of];
    for (sema::Base base_index : analysis.bases_of(x)) {
        const Entity &b = table[base_index];
        const sema::Class k = class_of_component(b).value();
        if (!b.virtual_base) {
            indirect_primary_bases(k, anchor, offset + b.details().offset,
                                   claims, visited);
            continue;
        }
        bool seen = false;
        for (sema::Class v : visited)
            seen = seen || v == k;
        if (seen)
            continue;
        visited.append(k);
        indirect_primary_bases(k, k, 0, claims, visited);
    }
}

const char *ClassLayout::virtual_base_allocation()
{
    Entity &x = table[c];
    table.set(x, &EntityDetails::nv_size, size);
    table.set(x, &EntityDetails::nv_alignment, alignment);
    if (!x.details().virtual_base_count)
        return "";
    OwnedArray<sema::Class> order;
    analysis.virtual_bases_in_graph_order(c, order);
    /* the virtual base class subobject of class v */
    auto subobject_of = [&](sema::Class v) -> Entity & {
        return table[analysis.virtual_base_of(c, v)];
    };
    Optional<const DynamicClass &> dyn = analysis.dynamic_of(c);
    OwnedArray<PrimaryClaim> claims;
    OwnedArray<sema::Class> visited, placed, work;
    indirect_primary_bases(c, {}, 0, claims, visited);
    /* v placed: the indirect primary bases of its subobjects with it */
    auto place_with = [&](sema::Class v) {
        placed.append(v);
        work.clear();
        work.append(v);
        while (!work.empty()) {
            sema::Class a = work.back();
            work.resize(work.size() - 1);
            uint64_t at = subobject_of(a).details().offset;
            for (const PrimaryClaim &k : claims) {
                if (!k.anchor || k.anchor.value() != a)
                    continue;
                table.set(subobject_of(k.virtual_class), &EntityDetails::offset,
                          at + k.offset);
                placed.append(k.virtual_class);
                work.append(k.virtual_class);
            }
        }
    };
    /* the virtual bases allocated with the primary base chain come first,
       their empty subobjects known before the others are placed (clang
       lays the primary base's subobjects out at its start) */
    auto with_primary_chain = [&](sema::Class v) {
        if (!dyn || !dyn->primary_base)
            return false;
        Entity &b = subobject_of(v);
        /* allocated with the primary base chain: at the offset of the
           primary base and of the virtual base within it */
        const Entity &pb = table[dyn->primary_base];
        sema::Class pk = analysis.base_class_of(dyn->primary_base);
        if (dyn->primary_is_virtual && pk == v) {
            table.set(b, &EntityDetails::offset, pb.details().offset);
        } else if (analysis.primary_chain_has(pk, v)) {
            table.set(
                b, &EntityDetails::offset,
                pb.details().offset +
                    table[analysis.virtual_base_of(pk, v)].details().offset);
        } else {
            return false;
        }
        record(v, b.details().offset, false);
        place_with(v);
        return true;
    };
    for (sema::Class v : order)
        with_primary_chain(v);
    for (sema::Class virtual_base : order) {
        const sema::Class v = virtual_base;
        Entity &b = subobject_of(v);
        bool done = false;
        for (sema::Class p : placed)
            done = done || p == v;
        if (done)
            continue;
        /* an indirect primary base: with the subobject whose primary base
           it is, in c's non-virtual part or placed with its virtual base
           (place_with) */
        bool claimed = false, in_c = false;
        uint64_t claimed_offset = 0;
        for (const PrimaryClaim &k : claims)
            if (k.virtual_class == v && !claimed) {
                claimed = true;
                in_c = !k.anchor;
                claimed_offset = k.offset;
            }
        if (claimed && in_c) {
            table.set(b, &EntityDetails::offset, claimed_offset);
            place_with(v);
            continue;
        }
        if (claimed)
            continue;
        /* the indirect primary bases placed with it, at their offsets */
        placed_with_base.clear();
        work.clear();
        work.append(v);
        OwnedArray<uint64_t> work_offsets;
        work_offsets.append(0);
        while (!work.empty()) {
            sema::Class a = work.back();
            uint64_t base_offset = work_offsets.back();
            work.resize(work.size() - 1);
            work_offsets.resize(work_offsets.size() - 1);
            for (const PrimaryClaim &k : claims)
                if (k.anchor && k.anchor.value() == a) {
                    placed_with_base.append(
                        EmptySubobject{.of = k.virtual_class,
                                       .offset = base_offset + k.offset});
                    work.append(k.virtual_class);
                    work_offsets.append(base_offset + k.offset);
                }
        }
        const char *rule = base(b);
        placed_with_base.clear();
        if (rule[0])
            return rule;
        place_with(v);
    }
    /* (an indirect primary base whose subobject was never placed: as any
       virtual base) */
    for (sema::Class virtual_base : order) {
        const sema::Class v = virtual_base;
        bool done = false;
        for (sema::Class p : placed)
            done = done || p == v;
        if (done)
            continue;
        const char *rule = base(subobject_of(v));
        if (rule[0])
            return rule;
        place_with(v);
    }
    return "";
}

/*
 * [abi:class-types] IV: the size is rounded up to a non-zero multiple of
 * the alignment.  [intro.object]/8: "Unless it is a bit-field, an object
 * with nonzero size shall occupy one or more bytes of storage": an empty
 * class is one byte.  The data size a derived class continues from is the
 * size for a POD for the purpose of layout ([abi:pod]), whose tail
 * padding is not reused.
 */
bool ClassLayout::zero_size_members_only(const Entity &x) const
{
    if (x.details().dynamic || x.details().base_count ||
        x.details().virtual_base_count)
        return false;
    bool any = false;
    for (sema::Field member : analysis.members_of(x)) {
        const Entity &m = table[member];
        if (m.bit_field && !m.details().bit_width)
            continue;
        if (analysis.size_of_type(m.type))
            return false;
        any = true;
    }
    return any;
}

const char *ClassLayout::finalization()
{
    Entity &x = table[c];
    table.set(x, &EntityDetails::alignment, alignment);
    raise_size(data_size());
    table.set(x, &EntityDetails::size, align_up(size, alignment));
    /* [ext:gnu_zero_length_array] a class whose data members are all arrays of
       zero elements or of unknown bound (flexible), or classes of such,
       with no base class or virtual table pointer, takes no bytes
       (clang's and GCC's) */
    x.no_bytes = !x.details().size && zero_size_members_only(x);
    if (!x.details().size)
        table.set(x, &EntityDetails::size, alignment);
    table.set(x, &EntityDetails::data_size, data_size());
    if (pod_for_layout(c))
        table.set(x, &EntityDetails::data_size, x.object_size());
    if (!x.details().virtual_base_count) {
        table.set(x, &EntityDetails::nv_size, x.details().data_size);
        table.set(x, &EntityDetails::nv_alignment, x.details().alignment);
    }
    return "";
}

} // namespace

const char *itanium_class_layout(SemanticAnalysis &analysis, sema::Class c)
{
    ClassLayout layout(analysis, c);
    const char *rule = layout.initialization();
    if (!rule[0])
        rule = layout.allocation_of_members();
    if (!rule[0])
        rule = layout.virtual_base_allocation();
    if (!rule[0])
        rule = layout.finalization();
    if (rule[0])
        analysis.entity_table.set(analysis.entity_table[c],
                                  &EntityDetails::size, 0);
    return rule;
}

} // namespace cplusplus
