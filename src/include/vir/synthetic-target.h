/* the synthetic register target of the allocator's tests (synthetic-target.c) */
#ifndef VCC_VIR_SYNTH_H
#define VCC_VIR_SYNTH_H

#include "vir/register-allocation.h"

namespace vir
{

struct SyntheticTarget {
    vir::TargetRegisters registers;
    uint32_t allocatable_integer_count,
        allocatable_float_count; /* argument registers per class */
    bool is_x86;
};

/* ni integer and nf float registers, the top ci and cf callee-saved; false (err) if below the minimum */
bool synth_init(vir::SyntheticTarget *t, uint32_t ni, uint32_t nf, uint32_t ci,
                uint32_t cf, bool x86, char *err, size_t en);

} // namespace vir
#endif
