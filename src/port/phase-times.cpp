/* phase-times.cpp: the totals of port/phase-times.h. */
#include "port/phase-times.h"

namespace port
{

std::atomic<unsigned long long> compile_nanoseconds, emit_nanoseconds,
    object_nanoseconds;
constinit thread_local PhaseCounters phase_counters;

} // namespace port
