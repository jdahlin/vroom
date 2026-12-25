/* phase-times.cpp: the totals of port/phase-times.h. */
#include "port/phase-times.h"

namespace port
{

std::atomic<unsigned long long> compile_nanoseconds, emit_nanoseconds,
    object_nanoseconds;
thread_local std::array<Perf, PhaseCount> phase_counters;

} // namespace port
