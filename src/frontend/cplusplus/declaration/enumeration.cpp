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

bool Enumeration::holds(EnumIndex enumeration, __int128 n) const
{
    const EnumProperties &known = properties(enumeration);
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
