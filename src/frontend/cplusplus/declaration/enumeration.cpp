/*
 * enumeration.cpp: sema::Enum, one enumeration ([dcl.enum]): what its
 * enum-head and its closing brace determine.
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::sema
{

void Enum::publish(const EnumProperties &replacement) const
{
    uint32_t next = static_cast<uint32_t>(analysis->enum_records.size()) + 1;
    analysis->enum_records.append(replacement);
    analysis->entity_table[id.index()].set(&entity_details::properties, next);
}

void Enum::declare(bool scoped, bool is_fixed, fundamental_type fixed) const
{
    EnumProperties head;
    head.scoped = scoped;
    head.fixed_underlying = is_fixed;
    head.underlying = fixed;
    if (is_fixed)
        /* [conv.prom]/4: as its underlying type promotes */
        head.promoted = analysis->promotion_of(fixed);
    publish(head);
}

void Enum::abandon() const
{
    EnumProperties unfinished = properties();
    unfinished.underlying = fundamental_type::none;
    unfinished.promoted = fundamental_type::none;
    publish(unfinished);
}

void Enum::type_enumerators(
    const owned_array<EnumeratorIndex> &enumerators) const
{
    for (EnumeratorIndex enumerator : enumerators)
        analysis->entity_table[enumerator.index()].type = type();
}

/* [dcl.enum]/7: "If the underlying type is not fixed, the type of each
   enumerator prior to the closing brace is determined as follows ..."; the
   underlying type is clang's (enum_specifier) */
bool Enum::define(unsigned positive_bits, unsigned negative_bits,
                  const owned_array<EnumeratorIndex> &enumerators) const
{
    const implementation_defined_behavior &b = analysis->tokens.files.behavior;
    EnumProperties known = properties();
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
    publish(known);
    analysis->entity_table[id.index()].defined = true;
    for (EnumeratorIndex enumerator : enumerators) {
        struct entity &constant = analysis->entity_table[enumerator.index()];
        __int128 value = integer_value(
            b, analysis->fundamental_of(constant.type), constant.value);
        constant.value = integer_wrap(b, known.underlying,
                                      static_cast<unsigned __int128>(value));
    }
    type_enumerators(enumerators);
    return true;
}

bool Enum::holds(__int128 n) const
{
    const EnumProperties &known = properties();
    if (known.fixed_underlying || !defined())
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
