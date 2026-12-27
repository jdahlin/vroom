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
    uint64_t ins = 0, cyc = 0;
    /* Linux: the nanoseconds the thread's counters were enabled, and those
       they counted in.  The kernel shares a CPU's counters between their
       users; over an interval in which `running` advanced less than
       `enabled`, ins and cyc lack what the thread ran meanwhile
       (performance_counted).  0 elsewhere: the counts are the thread's own */
    uint64_t enabled = 0, running = 0;
};

} // namespace port
#include <host/performance-counters.h>
namespace port
{

static inline port::Perf performance_subtract(port::Perf a, port::Perf b)
{
    return VCC_LITERAL(port::Perf, a.ins - b.ins, a.cyc - b.cyc,
                       a.enabled - b.enabled, a.running - b.running);
}

/* whether the counters counted all the thread ran from `before` to `after` */
static inline bool performance_counted(port::Perf before, port::Perf after)
{
    return after.enabled - before.enabled == after.running - before.running;
}

} // namespace port
#endif
