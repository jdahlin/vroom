/*
 * vperf: instructions and cycles retired by the calling thread, without
 * root, through XNU's thread_selfcounts (the counters proc_pid_rusage's
 * ri_instructions/ri_cycles sum up).  A read costs ~1 600 instructions /
 * ~500 cycles, so use it per job or per phase, never per token.
 *
 * Instruction counts barely depend on machine load (~0.5 % noise from
 * interrupts), which is what src/scripts/vbench.py compares; cycles do.
 */
#ifndef VCC_PORT_PERFORMANCE_COUNTERS_H
#define VCC_PORT_PERFORMANCE_COUNTERS_H

#include "common/literal.h"
#include <stdint.h>

namespace port
{

struct Perf {
    uint64_t ins, cyc;
};

} // namespace port
#include <host/performance-counters.h>
namespace port
{

static inline port::Perf performance_subtract(port::Perf a, port::Perf b)
{
    return VCC_LITERAL(port::Perf, a.ins - b.ins, a.cyc - b.cyc);
}

} // namespace port
#endif
