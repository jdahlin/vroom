/*
 * What the phases of a compile job cost, for v++ --batch: code generation adds
 * its own share, the driver the rest.
 */
#ifndef VCC_PORT_PHASE_TIMES_H
#define VCC_PORT_PHASE_TIMES_H

#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include "port/performance-counters.h"

namespace port
{

/* the front end and code generation; code generation and the assembler alone;
   finishing and writing the object */
enum class Phase : uint8_t { Compile, Emit, Object };

/* instructions and cycles by phase */
struct PhaseCounters {
    std::array<Perf, 3> of{};
    Perf &operator[](Phase phase)
    {
        return of[static_cast<size_t>(phase)];
    }
};

/* nanoseconds, over the jobs of every thread */
extern std::atomic<unsigned long long> compile_nanoseconds, emit_nanoseconds,
    object_nanoseconds;

/* instructions and cycles of the jobs this thread ran, by phase; an emit
   worker's are not counted */
extern thread_local constinit PhaseCounters phase_counters;

/* adds what this thread did since START to PHASE */
inline void phase_add(Phase phase, Perf start)
{
    Perf spent = performance_subtract(performance_now(), start);

    phase_counters[phase].ins += spent.ins;
    phase_counters[phase].cyc += spent.cyc;
}

} // namespace port
#endif
