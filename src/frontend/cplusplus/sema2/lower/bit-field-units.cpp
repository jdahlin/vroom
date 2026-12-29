/*
 * bit-field-units.cpp: a class's bit-fields divided into the units they are
 * accessed in, as clang's CGRecordLowering::accumulateBitFields does.
 */
module;

#include <algorithm>
#include <bit>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

/* the size of a general register: no wider unit is put together */
static constexpr uint64_t register_bytes = 8;

/* a member of the class as its layout has it, unnamed bit-fields too */
struct PlacedMember {
    Optional<DataMember> member;
    uint64_t bit = 0;
    uint64_t width = 0; /* of a bit-field */
    uint64_t bytes = 0; /* of what is none; of a barrier's declared type */
    bool is_bit_field = false;
    /* a bit-field of width zero, or an object of an empty class */
    bool takes_no_storage() const
    {
        return is_barrier() || (!is_bit_field && bytes == 0);
    }
    bool is_barrier() const
    {
        return is_bit_field && width == 0;
    }
};

class BitFieldDivision
{
  public:
    BitFieldDivision(Context &context, Class c, BitFieldUnitRules rules,
                     Table<DeclarationIndex, BitFieldUnit> &units)
        : context(context), c(c), rules(rules), units(units),
          size(context.layout(Type::of_class(c))->size)
    {
    }
    void run();

  private:
    void gather();
    void add_unnamed(Optional<UnnamedBitFieldIndex> &next,
                     Optional<DataMember> before);
    void divide_run(uint32_t &at);
    bool fits_naturally(uint64_t start, uint64_t bytes) const;
    uint64_t storage_limit(uint32_t from) const;
    ByteRange container(const PlacedMember &field) const;

    Context &context;
    Class c;
    BitFieldUnitRules rules;
    Table<DeclarationIndex, BitFieldUnit> &units;
    uint64_t size;
    /* what its bases and the pointers to its tables take at its start */
    uint64_t bases_end = 0;
    OwnedArray<PlacedMember> members;
};

void BitFieldDivision::add_unnamed(Optional<UnnamedBitFieldIndex> &next,
                                   Optional<DataMember> before)
{
    while (next) {
        auto after = next;
        UnnamedBitField field = c.next_unnamed_bit_field(after);
        if (before && before->index().precedes(field.before))
            return;
        next = after;
        members.append({.member = none_value,
                        .bit = field.bit_offset,
                        .width = field.width,
                        .bytes = context.layout(field.type)->size,
                        .is_bit_field = true});
    }
}

void BitFieldDivision::gather()
{
    auto unnamed = c.first_unnamed_bit_field();
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        add_unnamed(unnamed, *member);
        PlacedMember placed{.member = *member,
                            .bit = member->offset() * 8,
                            .is_bit_field = member->bit_width() != 0};
        auto of = member->type().as_class();
        if (placed.is_bit_field) {
            placed.bit += member->bit_shift();
            placed.width = member->declared_bit_width();
        } else if (!of || !of->is_empty()) {
            /* (a flexible array member has no layout: it is storage) */
            placed.bytes = 1;
            if (auto layout = context.layout(member->type()))
                placed.bytes = std::max<uint64_t>(layout->size, 1);
        }
        members.append(placed);
    }
    add_unnamed(unnamed, none_value);
}

/* whether an integer of `bytes` rounded up is aligned at `start` */
bool BitFieldDivision::fits_naturally(uint64_t start, uint64_t bytes) const
{
    uint64_t alignment = std::min<uint64_t>(std::bit_ceil(bytes), 16);
    return alignment <= c.alignment() && start % alignment == 0;
}

/* where the storage after a unit begins: that of the member `from` or one
   after it, or the class's tail padding a derived class may use */
uint64_t BitFieldDivision::storage_limit(uint32_t from) const
{
    for (uint32_t i = from; i < members.size(); i++)
        if (!members[i].takes_no_storage())
            return members[i].bit / 8;
    return c.nonvirtual_size();
}

/* one unit, of the bit-fields from `at` on, which is then the first one not
   in it.  A unit grows by the bit-fields up to the next that begins a byte,
   while it fits a register; the best so far is the widest that is a whole
   integer, with the padding after it */
void BitFieldDivision::divide_run(uint32_t &at)
{
    uint32_t first = at;
    uint64_t start = members[first].bit / 8;
    uint64_t bits = members[first].width;
    uint32_t best = first;
    uint64_t best_bytes = 0;
    for (uint32_t next = first + 1;; next++) {
        bool ended = next == members.size() || !members[next].is_bit_field;
        if (!ended && members[next].bit % 8) {
            bits = members[next].bit + members[next].width - start * 8;
            continue;
        }
        uint64_t bytes = (bits + 7) / 8;
        if (best == first) {
            best = next;
            best_bytes = bytes;
            if (!bytes)
                break;
        } else if (bytes > register_bytes)
            break;
        if (!rules.unaligned_is_cheap && !fits_naturally(start, bytes))
            break;
        uint64_t limit = storage_limit(next);
        uint64_t whole = std::bit_ceil(bytes);
        if (start + whole <= limit) {
            best = next;
            best_bytes = whole;
        }
        if (ended || members[next].is_barrier())
            break;
        bits = (limit - start) * 8 + members[next].width;
    }
    for (uint32_t i = first; i < best; i++)
        if (auto member = members[i].member)
            units[member->index()].access = {.start = start,
                                             .bytes = best_bytes};
    at = best;
}

/* [aapcs64]: "the container is accessed": the aligned integer of the declared
   type's size that holds a volatile bit-field, unless another memory location
   lies in it, or the class does not align it or hold it */
ByteRange BitFieldDivision::container(const PlacedMember &field) const
{
    uint64_t bytes = context.layout(field.member->type())->size;
    uint64_t start = field.bit / (bytes * 8) * bytes;
    uint64_t end = start + bytes;
    if (c.alignment() < bytes ||
        field.bit + field.member->bit_width() > end * 8 || end > size ||
        start < bases_end)
        return {};
    /* ([impl.clang]: a unit of that size which the field begins stays) */
    ByteRange unit = units[field.member->index()].access;
    if (unit.bytes == bytes && field.bit == unit.start * 8)
        return {};
    for (const PlacedMember &other : members) {
        uint64_t at = other.bit / 8;
        /* ([impl.clang]: a bit-field of width zero is as long as its type
           here; an empty class's object is in the way too) */
        if (!other.is_bit_field || other.is_barrier())
            if (at < end && (start < at || start < at + other.bytes))
                return {};
    }
    return {.start = start, .bytes = bytes};
}

void BitFieldDivision::run()
{
    gather();
    /* (clang looks at the class's own members alone: a derived class's
       volatile bit-field would share bytes with a base's member) */
    if (c.is_dynamic())
        bases_end = context.pointer_layout().size;
    for (BaseClass base : c.bases())
        if (!base.virtual_ && !base.base.is_empty())
            bases_end =
                std::max(bases_end, base.offset + base.base.nonvirtual_size());
    bool in_union = c.key() == ClassKey::Union;
    for (uint32_t i = 0; i < members.size();) {
        const PlacedMember &m = members[i];
        if (!m.is_bit_field)
            i++;
        else if (!in_union && !context.microsoft_layout())
            divide_run(i);
        else {
            /* (Microsoft's: a unit of the declared type; a union's: an
               integer that holds the width) */
            i++;
            if (!m.member)
                continue;
            uint64_t start = m.member->offset();
            uint64_t whole = context.layout(m.member->type())->size;
            if (in_union)
                whole = std::bit_ceil((m.member->bit_width() + 7U) / 8);
            units[m.member->index()].access = {
                .start = start, .bytes = std::min(whole, size - start)};
        }
    }
    for (const PlacedMember &m : members) {
        if (!m.is_bit_field || !m.member)
            continue;
        BitFieldUnit &unit = units[m.member->index()];
        unit.volatile_access = unit.access;
        if (!rules.volatile_containers)
            continue;
        if (ByteRange held = container(m); held.bytes)
            unit.volatile_access = held;
    }
}

} // namespace

void divide_bit_fields(Context &context, Class c, BitFieldUnitRules rules,
                       Table<DeclarationIndex, BitFieldUnit> &units)
{
    units.resize_zeroed(context.next_declaration());
    BitFieldDivision(context, c, rules, units).run();
}

} // namespace cplusplus::sema2

} // extern "C++"
