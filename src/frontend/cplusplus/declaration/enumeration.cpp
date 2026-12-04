/*
 * enumeration.cpp: sema::Enumeration, the analysis of enumerations
 * ([dcl.enum]).
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

const EnumProperties &Enumeration::properties(EnumIndex enumeration) const
{
    uint32_t stored =
        analysis.entity_table[enumeration.index()].details().properties;
    return records[stored - 1];
}

void Enumeration::publish(EnumIndex enumeration,
                          const EnumProperties &properties)
{
    uint32_t next = static_cast<uint32_t>(records.size()) + 1;
    records.append(properties);
    analysis.entity_table[enumeration.index()].set(&entity_details::properties,
                                                   next);
}

void Enumeration::declare(EnumIndex enumeration, bool scoped, bool is_fixed,
                          fundamental_type fixed)
{
    EnumProperties head;
    head.scoped = scoped;
    head.fixed_underlying = is_fixed;
    head.underlying = fixed;
    if (is_fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = analysis.promotion_of(fixed);
    publish(enumeration, head);
}

void Enumeration::abandon(EnumIndex enumeration)
{
    EnumProperties unfinished = properties(enumeration);
    unfinished.underlying = fundamental_type::none;
    unfinished.promoted = fundamental_type::none;
    publish(enumeration, unfinished);
}

fundamental_type Enumeration::underlying(qualified_type t) const
{
    optional<EnumIndex> enumeration = analysis.as_enumeration(t);
    if (!enumeration)
        return fundamental_type::none;
    return properties(enumeration.value()).underlying;
}

bool Enumeration::scoped(qualified_type t) const
{
    optional<EnumIndex> enumeration = analysis.as_enumeration(t);
    return enumeration && properties(enumeration.value()).scoped;
}

bool Enumeration::unscoped(qualified_type t) const
{
    optional<EnumIndex> enumeration = analysis.as_enumeration(t);
    return enumeration && !properties(enumeration.value()).scoped;
}

bool Enumeration::complete(EnumIndex enumeration, unsigned positive_bits,
                           unsigned negative_bits,
                           const owned_array<entity_index> &enumerators)
{
    const implementation_defined_behavior &b = analysis.tokens.files.behavior;
    EnumProperties known = properties(enumeration);
    if (!known.fixed_underlying) {
        unsigned int_width = fundamental_type_width(b, fundamental_type::int_);
        unsigned long_width =
            fundamental_type_width(b, fundamental_type::long_int);
        unsigned long_long_width =
            fundamental_type_width(b, fundamental_type::long_long_int);
        if (negative_bits) {
            if (negative_bits <= int_width && positive_bits < int_width)
                known.underlying = fundamental_type::int_;
            else if (negative_bits <= long_width && positive_bits < long_width)
                known.underlying = fundamental_type::long_int;
            else if (negative_bits <= long_long_width &&
                     positive_bits < long_long_width)
                known.underlying = fundamental_type::long_long_int;
            known.promoted = known.underlying;
        } else if (positive_bits <= int_width) {
            known.underlying = fundamental_type::unsigned_int;
            known.promoted = fundamental_type::int_;
            if (positive_bits == int_width)
                known.promoted = known.underlying;
        } else if (positive_bits <= long_width) {
            known.underlying = fundamental_type::unsigned_long_int;
            known.promoted = fundamental_type::long_int;
            if (positive_bits == long_width)
                known.promoted = known.underlying;
        } else if (positive_bits <= long_long_width) {
            known.underlying = fundamental_type::unsigned_long_long_int;
            known.promoted = fundamental_type::long_long_int;
            if (positive_bits == long_long_width)
                known.promoted = known.underlying;
        }
        if (known.underlying == fundamental_type::none)
            return false;
        known.positive_bits = static_cast<uint8_t>(positive_bits);
        known.negative_bits = static_cast<uint8_t>(negative_bits);
    }
    publish(enumeration, known);
    entity &definition = analysis.entity_table[enumeration.index()];
    definition.defined = true;
    for (entity_index enumerator : enumerators) {
        entity &constant = analysis.entity_table[enumerator];
        __int128 value = integer_value(
            b, analysis.fundamental_of(constant.type), constant.value);
        constant.value = integer_wrap(b, known.underlying,
                                      static_cast<unsigned __int128>(value));
        constant.type = definition.type;
    }
    return true;
}

bool Enumeration::holds(EnumIndex enumeration, __int128 n) const
{
    const EnumProperties &known = properties(enumeration);
    if (known.fixed_underlying ||
        !analysis.entity_table[enumeration.index()].defined)
        return true;
    unsigned neg = known.negative_bits;
    unsigned width = known.positive_bits;
    __int128 low = 0;
    if (neg) {
        if (width + 1 > neg)
            width = width + 1;
        else
            width = neg;
        low = -(static_cast<__int128>(1) << (width - 1));
        width = width - 1;
    }
    __int128 high = (static_cast<__int128>(1) << width) - 1;
    return n >= low && n <= high;
}

} // namespace cplusplus::sema
