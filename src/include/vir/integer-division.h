/*
 * A 32- or 64-bit x divided by a constant d through the high half of a product (Granlund and
 * Montgomery, "Division by Invariant Integers using Multiplication"; Warren, "Hacker's Delight",
 * chapter 10): the numbers vir/pass/constant-division.cpp writes instructions of.
 */
#ifndef VCC_VIR_INTEGER_DIVISION_H
#define VCC_VIR_INTEGER_DIVISION_H

#include <bit>
#include <cstdint>
#include "common/int128.h"

namespace vir
{

/* x, unsigned, is first shifted right by `before`; with h the high half of its product with
   multiplier, x / d is h >> shift, or with wide (a multiplier of one bit more than the word, the
   highest left out) (h + ((x - h) >> 1)) >> shift */
struct UnsignedDivision {
    uint64_t multiplier = 0;
    uint32_t before = 0, shift = 0;
    bool wide = false;
};

/* d: neither 0 nor a power of two, at most 2^(bits-1) */
constexpr UnsignedDivision unsigned_division(uint64_t d, uint32_t bits)
{
    const auto before = static_cast<uint32_t>(std::countr_zero(d));
    for (uint32_t zeros = 0;; zeros = before) {
        /* the least multiple of the divisor from 2^(bits+shift): right for every x below
           2^(bits-zeros) when it is less than 2^(shift+zeros) above */
        const uint64_t odd = d >> zeros;
        const auto shift = static_cast<uint32_t>(std::bit_width(odd)) - 1;
        const common::UInt128 power = common::UInt128{1} << (bits + shift);
        const auto quotient = static_cast<uint64_t>(power / odd);
        const auto above = odd - static_cast<uint64_t>(
                                     power - common::UInt128{quotient} * odd);
        if (zeros || above <= uint64_t{1} << shift)
            return {
                .multiplier = quotient + 1, .before = zeros, .shift = shift};
        if (!before) {
            const common::UInt128 twice = power / odd * 2;
            const auto rest =
                static_cast<uint64_t>(power - common::UInt128{quotient} * odd);
            auto multiplier = static_cast<uint64_t>(twice) + 1;
            if (common::UInt128{rest} * 2 >= odd)
                multiplier++;
            if (bits == 32)
                multiplier &= 0xffffffff;
            return {.multiplier = multiplier, .shift = shift, .wide = true};
        }
    }
}

/* with h the high half of the signed product with multiplier, plus x when `added`, x / d
   (d > 0) is (h >> shift) + (x < 0) */
struct SignedDivision {
    int64_t multiplier = 0;
    uint32_t shift = 0;
    bool added = false;
};

/* d: no power of two, below 2^(bits-1) */
constexpr SignedDivision signed_division(uint64_t d, uint32_t bits)
{
    const auto log = static_cast<uint32_t>(std::bit_width(d)) - 1;
    const common::UInt128 power = common::UInt128{1} << (bits - 1 + log);
    common::UInt128 multiplier = power / d;
    const auto rest = static_cast<uint64_t>(power - multiplier * d);
    const bool added = d - rest > uint64_t{1} << log;
    if (added) {
        multiplier = multiplier * 2;
        if (common::UInt128{rest} * 2 >= d)
            multiplier = multiplier + 1;
    }
    auto word = static_cast<uint64_t>(multiplier + 1);
    if (bits == 32)
        return {.multiplier = static_cast<int32_t>(static_cast<uint32_t>(word)),
                .shift = log - !added,
                .added = added};
    return {.multiplier = static_cast<int64_t>(word),
            .shift = log - !added,
            .added = added};
}

/* the number whose product with the odd d is 1 modulo 2^64: a multiple of d times it is the
   quotient (Newton: each step doubles the right bits, of which d * d has three) */
constexpr uint64_t odd_inverse(uint64_t d)
{
    uint64_t inverse = d;
    for (int step = 0; step < 5; step++)
        inverse *= 2 - d * inverse;
    return inverse;
}

} // namespace vir
#endif
