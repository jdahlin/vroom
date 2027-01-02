/* constraint-immediates.cpp: whether a number fits an immediate constraint letter of arm64's inline assembly
   (I, J, K, L, M, N). */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* 12 bits, or 12 bits shifted by 12: add's and sub's immediate */
static bool a64_arithmetic_immediate(I128 v)
{
    return v >= 0 && (v <= 4095 || (v <= 0xfff000 && !(v & 0xfff)));
}

/* whether one mov (movz, movn or orr) makes v in a register of width bits */
static bool a64_one_move(uint64_t v, uint32_t width)
{
    const uint64_t all = ~uint64_t{0} >> (64 - width);

    for (uint32_t shift = 0; shift < width; shift += 16) {
        const uint64_t rest = all & ~(uint64_t{0xffff} << shift);
        if (!(v & rest) || !(~v & rest))
            return true;
    }
    return a64_logical_immediate_is_encodable(v, width == 64);
}

bool codegen_constraint_immediate_fits(int ch, I128 v)
{
    switch (ch) {
    case 'I':
        return a64_arithmetic_immediate(v);
    case 'J':
        return a64_arithmetic_immediate(-v);
    case 'K':
        return a64_logical_immediate_is_encodable(static_cast<uint64_t>(v),
                                                  0) &&
               v == static_cast<I128>(static_cast<uint32_t>(v));
    case 'L':
        return a64_logical_immediate_is_encodable(static_cast<uint64_t>(v), 1);
    case 'M':
        return v == static_cast<I128>(static_cast<uint32_t>(v)) &&
               a64_one_move(static_cast<uint64_t>(v), 32);
    case 'N':
        return a64_one_move(static_cast<uint64_t>(v), 64);
    case 'i':
    case 'n':
    case 's':
        return true;
    default:
        return false;
    }
}

} // namespace codegen

} // extern "C++"
