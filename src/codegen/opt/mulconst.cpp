/*
 * mulconst.c: which constant multipliers a single shifted add can do (x * 3, 5 and 9 as x + (x << k)).
 *
 * em_mulconst(bits, rhs) returns k, or 0 for no recipe; 32- and 64-bit only.  Targets keep the
 * multiplication unless their machine has a profitable shifted-operand add (arm64 and x86-64's lea
 * use it).  Used by arch/a64/codegen and arch/x64/codegen.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

unsigned em_mulconst(unsigned bits, I128 rhs)
{
    if (bits != 32 && bits != 64)
        return 0;
    uint64_t selected = 0;
    if (bits == 32) {
        selected = static_cast<uint32_t>(rhs);
    } else {
        selected = static_cast<uint64_t>(rhs);
    }
    switch (selected) {
    case 3:
        return 1;
    case 5:
        return 2;
    case 9:
        return 3;
    default:
        return 0;
    }
}
} // namespace codegen

} // extern "C++"
