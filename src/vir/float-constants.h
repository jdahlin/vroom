/*
 * float-constants.h: floating-point constants of a VIR function as the host's numbers, and fcmp of
 * two of them (the interpreter, the simplifier, unroll).
 */
#ifndef VCC_VIR_FLOAT_CONSTANTS_H
#define VCC_VIR_FLOAT_CONSTANTS_H

#include <bit>

#include "vir/vir.h"

namespace vir
{

/* fcmp with condition code (SPEC-vir 7.2) */
inline bool float_compare(uint32_t code, double a, double b)
{
    /* a NaN is the one value unequal to itself */
    const bool unordered = a != a || b != b;

    switch (code) {
    case 0:
        return !unordered && a == b;
    case 1:
        return unordered || a != b;
    case 2:
        return !unordered && a < b;
    case 3:
        return !unordered && a <= b;
    case 4:
        return !unordered && a > b;
    case 5:
        return !unordered && a >= b;
    case 6:
        return unordered;
    default:
        return !unordered && a != b;
    }
}

/* v is an f32 or f64 constant: *value, exactly */
inline bool float_constant(const vir::Function *f, uint32_t v, double *value)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Fconst)
        return false;
    if (in.type == vir::Type::F32)
        *value = std::bit_cast<float>(in.b);
    else if (in.type == vir::Type::F64)
        *value = std::bit_cast<double>(static_cast<uint64_t>(in.b) |
                                       static_cast<uint64_t>(in.c) << 32);
    else
        return false;
    return true;
}

} // namespace vir
#endif
