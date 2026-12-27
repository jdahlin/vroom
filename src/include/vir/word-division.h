/*
 * An unsigned 16-bit x divided by a constant d, by the high half of a product (Granlund and
 * Montgomery, "Division by Invariant Integers using Multiplication"): vir/pass/lane-division.cpp
 * and the front ends' lane operations (codegen/lane-operations.h) write the same instructions.
 */
#ifndef VCC_VIR_WORD_DIVISION_H
#define VCC_VIR_WORD_DIVISION_H

#include <bit>
#include <cstdint>

namespace vir
{

/* with h = x * multiplier >> 16, x / d is h >> shift; wide: (h + ((x - h) >> 1)) >> shift, for a
   multiplier of 17 bits, whose highest is left out.  multiplier 0: x >> shift */
struct WordDivision {
    uint32_t multiplier = 0, shift = 0;
    bool wide = false;
};

/* d: 1 .. 65535 */
constexpr WordDivision word_division(uint32_t d)
{
    if (std::has_single_bit(d))
        return {.shift = static_cast<uint32_t>(std::countr_zero(d))};
    for (uint32_t shift = 0; shift < 16; shift++) {
        /* the least multiple of d from 2^(16+shift): exact for every x when it is at most
           2^shift above */
        const uint64_t power = uint64_t{1} << (16 + shift);
        const uint64_t multiplier = (power + d - 1) / d;
        if (multiplier < 0x10000 && multiplier * d - power <= uint64_t{1}
                                                                  << shift)
            return {.multiplier = static_cast<uint32_t>(multiplier),
                    .shift = shift};
    }
    const auto bits = static_cast<uint32_t>(std::bit_width(d - 1));
    const uint64_t above = (uint64_t{1} << bits) - d;
    return {.multiplier = static_cast<uint32_t>((above << 16) / d + 1),
            .shift = bits - 1,
            .wide = true};
}

constexpr uint32_t word_divide(uint32_t x, WordDivision by)
{
    if (!by.multiplier)
        return x >> by.shift;
    const uint32_t high = (x * by.multiplier) >> 16;
    if (by.wide)
        return (high + ((x - high) >> 1)) >> by.shift;
    return high >> by.shift;
}

} // namespace vir
#endif
