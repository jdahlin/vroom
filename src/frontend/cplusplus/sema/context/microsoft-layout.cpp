/*
 * microsoft-layout.cpp: [abi:class-types] as Microsoft's compiler lays a
 * class out ([ext:microsoft_declspec] targets): clang's
 * MicrosoftRecordLayoutBuilder.  The pointers to a class's own virtual
 * tables are put among what was placed, so everything is placed as though
 * they were not there and moved by their room, known once the alignments
 * are.
 */
module;

#include <array>
#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [class.virtual]/2: whether a base class of `c`, direct or not, declares the
   virtual function `f`; into `first` go those that override no other.  Each
   class is asked once, however many paths lead to it: `walked` are those
   that were, `have` those of them that declare or inherit it */
struct BaseWalk {
    IndexSet<DeclarationIndex> walked, have;
};
static bool declared_in_base(Class c, Function f, BaseWalk &walk,
                             IndexSet<DeclarationIndex> &first)
{
    bool found = false;
    for (BaseClass base : c.bases()) {
        const DeclarationIndex index = base.base.index();
        if (walk.walked.insert(index)) {
            const bool earlier = declared_in_base(base.base, f, walk, first);
            const bool here = same_virtual_function(base.base, f).has_value();
            if (here && !earlier)
                first.insert(index);
            if (here || earlier)
                walk.have.insert(index);
        }
        found = found || walk.have.contains(index);
    }
    return found;
}
static bool declared_in_base(Class c, Function f,
                             IndexSet<DeclarationIndex> &first)
{
    BaseWalk walk;
    return declared_in_base(c, f, walk, first);
}

/* `c` or a base class subobject in its non-virtual part is among `classes` */
static bool holds_one_of(Class c, const IndexSet<DeclarationIndex> &classes)
{
    bool found = classes.contains(c.index());
    for (BaseClass base : c.bases())
        found = found || (!base.virtual_ && holds_one_of(base.base, classes));
    return found;
}

/* cl.exe's (SPEC-msvc-layout.md): a constructor or destructor is taken to run
   the program's code in a class under construction.  A destructor defaulted
   on its first declaration does not, and with a default constructor so
   defaulted no constructor does, whatever the others are; an inherited one is
   its base class's.  (clang counts every one declared.) */
static bool has_structor_code(Class c)
{
    auto destructor = c.destructor();
    bool ends =
        destructor && !destructor->is_implicit() && !destructor->is_defaulted();
    bool begins = false;
    for (Declaration d : c.members()) {
        auto f = d.as_function();
        if (auto t = d.as_template(); t && t->pattern())
            f = t->pattern()->as_function();
        if (!f || !f->is_constructor() || f->is_implicit() ||
            f->inherited_from())
            continue;
        if (f->is_defaulted() && f->parameters().empty())
            return ends;
        begins = true;
    }
    return begins || ends;
}

/* `c` or a base class of it has a bit-field; `seen` are those asked */
static bool has_bit_field(Class c, IndexSet<DeclarationIndex> &seen)
{
    if (!seen.insert(c.index()))
        return false;
    bool found = c.first_unnamed_bit_field().has_value();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            found = found || member->bit_width();
    for (BaseClass base : c.bases())
        found = found || has_bit_field(base.base, seen);
    return found;
}

MicrosoftClassLayout::MicrosoftClassLayout(Context &context, Class c)
    : context(context), c(c), union_(c.key() == ClassKey::Union),
      overlaps_empty_bases(c.symbol_attributes().empty_bases)
{
    SymbolAttributes of_class = c.symbol_attributes();
    /* (Microsoft's ignores a #pragma pack wider than a pointer) */
    if (of_class.alignment_limit &&
        of_class.alignment_limit <= context.pointer_layout().alignment)
        limit = of_class.alignment_limit;
    if (of_class.packed)
        limit = 1;
}

uint32_t MicrosoftClassLayout::capped(uint32_t wanted) const
{
    if (limit)
        return std::min(wanted, limit);
    return wanted;
}

void MicrosoftClassLayout::run()
{
    if (!place_bases() || !place_members())
        return;
    /* (cl.exe's: nothing but empty members at zero is a class of no bytes) */
    if (only_empty && size == 1 && c.bases().empty() && !c.is_polymorphic() &&
        (union_ || !c.first_unnamed_bit_field()))
        size = 0;
    place_pointers();
    size = common::valign_up(size, capped(alignment));
    nonvirtual_size = size;
    /* (the class's own __declspec(align) and alignas come in here: they move
       nothing in its non-virtual part) */
    required = std::max(required, c.symbol_attributes().alignment);
    place_virtual_bases();
    finalize();
}

/* those that begin with a virtual function table pointer in order, the first
   of them the primary one, then the others: what leads the class is the first
   placed's */
bool MicrosoftClassLayout::place_bases()
{
    /* (a base the model did not lay out leaves this one unlaid too) */
    for (BaseClass base : c.bases())
        if (base.base.alignment() == 0)
            return false;
    for (BaseClass base : c.bases())
        if (base.base.has_overlapping_members() &&
            base.base.nonvirtual_size() == 0 &&
            (base.virtual_ || c.bases().size() > 1))
            return not_shared(c.where());
    if (c.has_overlapping_members())
        for (BaseClass base : c.bases()) {
            (void)holds(base.base, overlapping, held);
            IndexSet<DeclarationIndex> seen;
            after_bit_field = after_bit_field || has_bit_field(base.base, seen);
        }
    for (bool shares : {true, false})
        for (BaseClass base : c.bases()) {
            Class type = base.base;
            if (base.virtual_ || type.has_leading_table_pointer() != shares)
                continue;
            if (!previous)
                leads_with_empty = type.leads_with_empty();
            /* (a byte between one that ends with a subobject of no bytes and
               one that leads with one) */
            else if (previous->ends_with_empty() && type.leads_with_empty() &&
                     !overlaps_empty_bases)
                size++;
            place_base(base);
            previous = type;
        }
    data_size = size;
    return true;
}

void MicrosoftClassLayout::place_base(BaseClass base)
{
    Class type = base.base;
    ends_with_empty = type.ends_with_empty();
    uint32_t wanted = capped(type.alignment());
    alignment = std::max(alignment, wanted);
    required = std::max(required, type.required_alignment());
    if (overlaps_empty_bases && !base.virtual_ && type.is_empty() &&
        type.nonvirtual_size() == 0) {
        base.place(context, 0);
        return;
    }
    size = common::valign_up(size, std::max(wanted, type.required_alignment()));
    base.place(context, size);
    size += type.nonvirtual_size();
}

/* one of its own where no non-virtual base begins with one: a class whose
   bases are not polymorphic, or that declares a virtual function none of
   theirs is overridden by */
bool MicrosoftClassLayout::own_function_table_pointer() const
{
    if (!c.is_polymorphic() || c.primary_base())
        return false;
    bool inherited = false;
    for (BaseClass base : c.bases())
        inherited = inherited || base.base.is_polymorphic();
    if (!inherited)
        return true;
    bool introduces = false;
    IndexSet<DeclarationIndex> first;
    for (Declaration d : c.members())
        if (auto f = d.as_function();
            f && f->is_virtual() &&
            f->constexpr_kind() != ConstexprKind::Consteval)
            introduces = introduces || !declared_in_base(c, *f, first);
    return introduces;
}

void MicrosoftClassLayout::place_pointers()
{
    ObjectLayout pointer = context.pointer_layout();
    uint32_t aligned = capped(pointer.alignment);
    /* (the room is a multiple of what the rest is aligned to) */
    uint32_t step = std::max(required, alignment);
    leading_table_pointer = c.primary_base().has_value();
    if (c.has_virtual_bases()) {
        uint64_t site = 0;
        Optional<BaseClass> shared;
        for (BaseClass base : c.bases()) {
            if (base.virtual_)
                continue;
            if (!shared && base.base.has_virtual_bases())
                shared = base;
            uint64_t end = base.offset + base.base.nonvirtual_size();
            /* (cl.exe's: of a class with empty_bases, the furthest one) */
            if (overlaps_empty_bases)
                end = std::max(site, end);
            site = end;
        }
        if (shared) {
            base_table_pointer =
                shared->offset + shared->base.base_table_pointer();
        } else {
            base_table_pointer = common::valign_up(site, aligned);
            move(site, common::valign_up(
                           base_table_pointer + pointer.size - site, step));
            alignment = std::max(alignment, aligned);
        }
    }
    if (own_function_table_pointer()) {
        uint64_t by = common::valign_up(pointer.size, step);
        move(0, by);
        base_table_pointer += by;
        alignment = std::max(alignment, aligned);
        leading_table_pointer = true;
    }
}

void MicrosoftClassLayout::move(uint64_t site, uint64_t by)
{
    size += by;
    for (BaseClass base : c.bases())
        if (!base.virtual_ && base.offset >= site)
            base.place(context, base.offset + by);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        DataMember moved = *member;
        if (moved.bit_width())
            moved.place_bit_field(context, moved.offset() + by,
                                  moved.bit_shift());
        else
            moved.place(context, moved.offset() + by);
    }
    for (auto next = c.first_unnamed_bit_field(); next;) {
        UnnamedBitFieldIndex at = *next;
        UnnamedBitField field = c.next_unnamed_bit_field(next);
        c.place_unnamed_bit_field(context, at, field.bit_offset + by * 8);
    }
}

/* [impl.clang]: a virtual base whose virtual functions are called while the
   object is constructed or destroyed, by a class that overrides them there:
   one of a base class that has it already, or that a constructor or
   destructor here may make it; #pragma vtordisp(0) leaves the latter out, 2
   takes every base with a virtual function table */
void MicrosoftClassLayout::displaced_bases(
    IndexSet<DeclarationIndex> &out) const
{
    ConstructionDisplacement mode = c.symbol_attributes().displacement;
    if (mode == ConstructionDisplacement::Always) {
        for (BaseClass each : c.virtual_bases())
            if (each.base.has_leading_table_pointer())
                out.insert(each.base.index());
        return;
    }
    for (BaseClass base : c.bases())
        for (BaseClass inner : base.base.virtual_bases())
            if (inner.construction_displacement)
                out.insert(inner.base.index());
    if (mode == ConstructionDisplacement::Never || !has_structor_code(c))
        return;
    IndexSet<DeclarationIndex> first;
    for (Declaration d : c.members())
        if (auto f = d.as_function();
            f && f->is_virtual() && !f->is_pure() &&
            !f->name().is_destructor() &&
            f->constexpr_kind() != ConstexprKind::Consteval)
            (void)declared_in_base(c, *f, first);
    for (BaseClass each : c.virtual_bases())
        if (holds_one_of(each.base, first))
            out.insert(each.base.index());
}

/* after the non-virtual part, as a complete object's constructor initializes
   them: four bytes before one with a vtordisp, and between two as the byte
   between non-virtual bases */
void MicrosoftClassLayout::place_virtual_bases()
{
    if (!c.has_virtual_bases())
        return;
    constexpr uint32_t displacement = 4;
    for (BaseClass each : c.virtual_bases())
        required = std::max(required, each.base.required_alignment());
    uint32_t aligned = std::max(capped(displacement), required);
    IndexSet<DeclarationIndex> displaced;
    displaced_bases(displaced);
    OwnedArray<Class> order;
    construction_order(c, order);
    previous = none_value;
    for (Class type : order) {
        BaseClass base = *c.virtual_base(type);
        bool displaces = displaced.contains(type.index());
        bool apart = previous && previous->ends_with_empty() &&
                     type.leads_with_empty() && !overlaps_empty_bases;
        if (displaces || apart) {
            size = common::valign_up(size, aligned) + displacement;
            alignment = std::max(alignment, aligned);
        }
        if (displaces)
            base.displace_construction(context);
        place_base(base);
        previous = type;
    }
}

bool MicrosoftClassLayout::place_members()
{
    auto unnamed = c.first_unnamed_bit_field();
    for (Declaration d : c.members())
        if (auto member = d.as_data_member();
            member &&
            (!place_unnamed(unnamed, *member) || !place_member(*member)))
            return false;
    return place_unnamed(unnamed, none_value);
}

/* the unnamed bit-fields written before `member` (all that are left, given
   none): one of width zero ends the unit of the bit-field before it, and
   says nothing anywhere else */
bool MicrosoftClassLayout::place_unnamed(Optional<UnnamedBitFieldIndex> &cursor,
                                         Optional<DataMember> member)
{
    while (cursor) {
        auto at = cursor;
        UnnamedBitField field = c.next_unnamed_bit_field(at);
        if (member && member->index().precedes(field.before))
            break;
        auto written = *cursor;
        cursor = at;
        auto of =
            bit_field(field.type, field.width, field.alignment, field.packed);
        if (!of)
            return false;
        uint64_t bit = 0;
        if (of->width) {
            Placed placed = place_bit_field(*of);
            bit = placed.unit * 8 + placed.shift;
        } else {
            end_unit(*of);
            if (!union_)
                bit = size * 8;
        }
        c.place_unnamed_bit_field(context, written, bit);
    }
    return true;
}

/* __declspec(align) and alignas raise a bit-field's alignment, not what the
   class requires */
Optional<MicrosoftClassLayout::BitField>
MicrosoftClassLayout::bit_field(Type type, uint32_t width, uint32_t asked,
                                bool packed)
{
    auto natural = context.layout(type);
    if (!natural)
        return none_value;
    uint32_t wanted = capped(natural->alignment);
    if (packed)
        wanted = 1;
    return BitField{
        .type = {.size = natural->size, .alignment = std::max(wanted, asked)},
        .width = width};
}

/* in the unit of the bit-field before it when the types' sizes are the same
   and it fits, else in a unit of its own type's size; every one of a union
   at its start, which [impl.clang] does not align the union to */
MicrosoftClassLayout::Placed
MicrosoftClassLayout::place_bit_field(const BitField &field)
{
    uint64_t bits = field.type.size * 8;
    if (!union_ && in_unit && unit_size == field.type.size &&
        field.width <= bits_left) {
        /* (one of more bits than the model's shift counts: named by the word
           that it begins in) */
        uint64_t first = bits - bits_left, words = 0;
        if (bits > 128)
            words = first / 64;
        Placed found{.unit = size - unit_size + words * 8,
                     .shift = static_cast<uint8_t>(first - words * 64)};
        bits_left -= field.width;
        return found;
    }
    in_unit = true;
    after_bit_field = true;
    only_empty = false;
    unit_size = field.type.size;
    if (union_) {
        size = std::max(size, field.type.size);
        data_size = size;
        return {};
    }
    uint64_t unit = common::valign_up(size, field.type.alignment);
    size = unit + field.type.size;
    data_size = size;
    alignment = std::max(alignment, field.type.alignment);
    bits_left = bits - field.width;
    return {.unit = unit};
}

void MicrosoftClassLayout::end_unit(const BitField &field)
{
    if (!in_unit) {
        /* (cl.exe's: beside it, empty members do take room) */
        if (!union_) {
            after_bit_field = true;
            if (only_empty)
                data_size = size;
        }
        return;
    }
    in_unit = false;
    if (union_) {
        size = std::max(size, field.type.size);
        data_size = size;
        return;
    }
    size = common::valign_up(size, field.type.alignment);
    data_size = size;
    alignment = std::max(alignment, field.type.alignment);
}

/* a member's type's alignment under the limit, raised by what it and its
   class type require */
bool MicrosoftClassLayout::place_member(DataMember member)
{
    SymbolAttributes asked = member.symbol_attributes();
    /* [impl.clang]: a typedef-name's aligned is required as the member's */
    asked.alignment = std::max(asked.alignment, asked.alias_alignment);
    if (member.bit_width()) {
        auto of = bit_field(member.type(), member.bit_width(), asked.alignment,
                            asked.packed);
        if (!of)
            return false;
        Placed at = place_bit_field(*of);
        /* (one the model reads by bytes is named by the byte it begins
           in) */
        if (member.is_packed_bit_field())
            at = {.unit = at.unit + at.shift / 8u,
                  .shift = static_cast<uint8_t>(at.shift % 8u)};
        member.place_bit_field(context, at.unit, at.shift);
        return true;
    }
    auto natural = context.member_object_layout(member.type());
    if (!natural) {
        /* (any other type without a layout was refused where it is written;
           a template's has one in an instantiation) */
        if (member.element_type().as_member_pointer() &&
            !c.members().is_templated())
            context.not_yet(member.where(), "abi:member-pointers",
                            "a member that points to a member of a class that "
                            "is incomplete or has a virtual base by "
                            "Microsoft's ABI");
        return false;
    }
    in_unit = false;
    uint32_t demanded = asked.alignment;
    if (auto of = member.element_type().as_class()) {
        ends_with_empty = of->ends_with_empty();
        demanded = std::max(demanded, of->required_alignment());
    }
    required = std::max({required, demanded, uint32_t{1}});
    uint32_t wanted = capped(natural->alignment);
    if (asked.packed)
        wanted = 1;
    wanted = std::max(wanted, demanded);
    alignment = std::max(alignment, wanted);
    if (auto of = member.type().as_class();
        of && member.is_overlapping() && of->nonvirtual_size() == 0)
        return empty_member(member, *of, wanted);
    if (c.has_overlapping_members() && !union_) {
        auto of = member.element_type().as_class();
        if (of && holds(*of, overlapping, held))
            return not_shared(member.where());
        /* (cl.exe puts later ones into the room before this one) */
        if ((only_empty || size > data_size) &&
            common::valign_up(data_size, wanted) != data_size)
            return not_shared(member.where());
    }
    uint64_t offset =
        member_offset({.size = natural->size, .alignment = wanted});
    if (!first_member)
        first_member = offset;
    only_empty = false;
    member.place(context, offset);
    return true;
}

bool MicrosoftClassLayout::holds(Class type,
                                 const IndexSet<DeclarationIndex> &classes,
                                 IndexSet<DeclarationIndex> &seen)
{
    if (!seen.insert(type.index()))
        return false;
    bool found = classes.contains(type.index());
    for (BaseClass base : type.bases())
        if (holds(base.base, classes, seen))
            found = true;
    for (Declaration d : type.members())
        if (auto member = d.as_data_member())
            if (auto of = member->element_type().as_class();
                of && holds(*of, classes, seen))
                found = true;
    return found;
}

/* the end of the ones before it */
uint64_t MicrosoftClassLayout::member_offset(const Component &wanted)
{
    uint64_t offset = 0;
    if (!union_)
        offset = common::valign_up(data_size, wanted.alignment);
    size = std::max(size, offset + wanted.size);
    data_size = std::max(data_size, offset + wanted.size);
    return offset;
}

bool MicrosoftClassLayout::not_shared(Location at)
{
    context.not_yet(at, "dcl.attr.nouniqueaddr",
                    "the place Microsoft's compiler gives this member of a "
                    "class with [[msvc::no_unique_address]]");
    return false;
}

/* cl.exe's (SPEC-msvc-layout.md): the place of the first member that is no
   bit-field, or the end where there is none; with one of its type before it,
   past all of them.  It takes no room from the members after it */
bool MicrosoftClassLayout::empty_member(DataMember member, Class type,
                                        uint32_t wanted)
{
    uint64_t offset = 0;
    if (!union_) {
        IndexSet<DeclarationIndex> among_held;
        IndexSet<DeclarationIndex> among_overlapping;
        if (wanted > 1 || holds(type, held, among_held))
            return not_shared(member.where());
        offset = first_member.value_or(data_size);
        bool repeated = holds(type, overlapping, among_overlapping);
        if (repeated)
            offset = size;
        /* (behind a bit-field, a base's too, it does take room) */
        if (after_bit_field && (repeated || !first_member))
            data_size = offset + 1;
        else if (!first_member)
            only_empty = true;
        (void)holds(type, held, overlapping);
    } else if (!first_member && !after_bit_field) {
        only_empty = true;
    }
    size = std::max(size, offset + 1);
    if (!first_member)
        first_member = offset;
    member.place(context, offset);
    return true;
}

/* sizeof rounded to what is aligned and required; a class of no bytes is as
   big as it is aligned, and takes none as a base */
void MicrosoftClassLayout::finalize()
{
    alignment = std::max(alignment, required);
    uint64_t total =
        common::valign_up(size, std::max(capped(alignment), required));
    if (!total) {
        total = alignment;
        ends_with_empty = true;
        leads_with_empty = true;
    }
    /* (cl.exe's: no byte sets these apart from the base before) */
    if (only_empty)
        leads_with_empty = false;
    if (overlaps_empty_bases) {
        ends_with_empty = false;
        leads_with_empty = false;
    }
    if (base_table_pointer > UINT32_MAX) {
        context.not_yet(c.where(), "class.mi",
                        "a class of this size with virtual bases");
        return;
    }
    c.record_layout(context, {.size = total,
                              .alignment = alignment,
                              .data_size = total,
                              .nonvirtual_size = nonvirtual_size,
                              .nonvirtual_alignment = alignment,
                              .required_alignment = required,
                              .ends_with_empty = ends_with_empty,
                              .leads_with_empty = leads_with_empty,
                              .leading_table_pointer = leading_table_pointer,
                              .base_table_pointer =
                                  static_cast<uint32_t>(base_table_pointer)});
}

} // namespace cplusplus::sema

} // extern "C++"
