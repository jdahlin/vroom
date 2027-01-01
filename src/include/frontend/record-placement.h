/* record-placement.h: where the members of a struct, union or class go by the
   Itanium C++ ABI and the C ABIs under it: clang's ItaniumRecordLayoutBuilder,
   of C and C++ */
#ifndef VCC_FRONTEND_RECORD_PLACEMENT_H
#define VCC_FRONTEND_RECORD_PLACEMENT_H

#include <algorithm>
#include <bit>
#include <stdint.h>

#include "common/bytes.h"
#include "common/keep-extremum.h"

namespace frontend
{

/* a bit-field to place: its type's size and alignment in bytes, what
   aligned(N) asks, and whether it or its record is packed */
struct PlacedBitField {
    uint64_t size = 0;
    uint32_t alignment = 1;
    uint32_t asked = 0;
    uint32_t width = 0;
    bool packed = false;
};

/* the bit it begins at, and what it aligns the record to */
struct BitPlace {
    uint64_t bit = 0;
    uint32_t alignment = 1;
};

/* a record as far as its members are placed */
class RecordPlacement
{
  public:
    bool union_ = false;
    /* ms_struct, -mms-bitfields, MinGW's default: bit-fields share a unit
       only with ones whose type has the same size */
    bool units = false;
    /* #pragma pack; 0: none */
    uint32_t limit = 0;
    /* its data so far, in bits (a bit-field ends within a byte; with
       `units`, a whole unit is taken) */
    uint64_t data_bits = 0;
    /* its size so far */
    uint64_t size = 0;

    RecordPlacement(bool union_, bool units, uint32_t limit)
        : union_(union_), units(units), limit(limit)
    {
    }

    uint64_t data_bytes() const
    {
        return (data_bits + 7) / 8;
    }

    /* what a member is aligned to that is no bit-field */
    uint32_t member_alignment(uint32_t natural, uint32_t asked,
                              bool packed) const
    {
        uint32_t wanted = std::max(packed ? 1 : natural, asked);
        return limit ? std::min(wanted, limit) : wanted;
    }

    /* ... and of a fundamental type with `units`: to its size, whatever a
       typedef says */
    static uint32_t unit_alignment(uint64_t size, uint32_t natural)
    {
        if (size > natural && std::has_single_bit(size))
            return static_cast<uint32_t>(size);
        return natural;
    }

    uint64_t next_offset(uint32_t alignment) const
    {
        return union_ ? 0 : common::valign_up(data_bytes(), alignment);
    }

    void take(uint64_t offset, uint64_t bytes)
    {
        data_bits = std::max(data_bits, (offset + bytes) * 8);
        size = std::max(size, offset + bytes);
        end_unit();
    }

    /* what comes next shares no unit with the bit-field before it */
    void end_unit()
    {
        unit_left = last_unit = 0;
    }

    /* [impl.clang] at the next bit, when it fits in a unit of its type's size
       aligned to its type; else at the next such unit, as one of width zero.
       A packed one at the next bit, whatever unit it ends in; aligned(N)
       moves one that fits; under #pragma pack there is no padding but for an
       N within its limit, and packed changes nothing of what the record is
       aligned to */
    BitPlace place_bits(const PlacedBitField &field)
    {
        return units ? place_in_units(field) : place_at_next_bit(field);
    }

  private:
    /* the bits left of the last bit-field's unit, and that unit's (0: none) */
    uint64_t unit_left = 0;
    uint64_t last_unit = 0;

    uint32_t bits_alignment(const PlacedBitField &field, uint32_t natural) const
    {
        if (limit && field.width)
            return std::min(std::max(natural, field.asked), limit);
        return std::max(field.packed && field.width ? 1 : natural, field.asked);
    }

    BitPlace place_at_next_bit(const PlacedBitField &field)
    {
        /* (without `limit`, whose bit-fields have no padding) */
        uint64_t aligned = uint64_t{field.asked} * 8;
        if (!field.packed || !field.width)
            aligned = std::max(aligned, uint64_t{field.alignment} * 8);
        common::keep_max(aligned, uint64_t{1});
        BitPlace place{.bit = union_ ? 0 : data_bits,
                       .alignment = bits_alignment(field, field.alignment)};
        if (!field.width ||
            (!limit && place.bit % aligned + field.width > field.size * 8))
            place.bit = common::valign_up(place.bit, aligned);
        else if (field.asked && (!limit || field.asked <= limit))
            place.bit = common::valign_up(place.bit, uint64_t{field.asked} * 8);
        data_bits = std::max(data_bits, place.bit + field.width);
        size = std::max(size, data_bytes());
        return place;
    }

    BitPlace place_in_units(const PlacedBitField &field)
    {
        const uint64_t unit = field.size * 8;
        /* (one of width zero after no bit-field does nothing) */
        bool nothing = !last_unit && !field.width;
        if (last_unit != unit || unit_left < field.width)
            end_unit();
        BitPlace place{
            .bit = union_ ? 0 : data_bits - unit_left,
            .alignment = bits_alignment(
                field, nothing ? 1 : static_cast<uint32_t>(field.size))};
        if (union_) {
            place.alignment = 1;
            data_bits = std::max(data_bits, field.width ? unit : 8);
        } else {
            if (!field.width || field.width > unit_left) {
                bool at_bit =
                    !field.asked &&
                    (nothing || (field.packed && field.width && !limit));
                if (!at_bit)
                    place.bit = common::valign_up(
                        place.bit, uint64_t{place.alignment} * 8);
                end_unit();
            }
            if (field.width) {
                if (!unit_left) {
                    data_bits = place.bit + unit;
                    unit_left = unit;
                }
                unit_left -= field.width;
                last_unit = unit;
            } else {
                end_unit();
                data_bits = common::valign_up(place.bit, 8);
            }
        }
        size = std::max(size, data_bytes());
        return place;
    }
};

} // namespace frontend
#endif
