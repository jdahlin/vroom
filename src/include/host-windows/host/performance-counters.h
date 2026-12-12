#ifndef VCC_HOST_PERFORMANCE_COUNTERS_H
#define VCC_HOST_PERFORMANCE_COUNTERS_H
/* port::performance_now() for Windows: the thread's cycle count; there are
   no retired-instruction counters without a driver, so ins is 0. */
#include <windows.h>
#include <stdint.h>

namespace port
{

static inline port::Perf performance_now()
{
    ULONG64 cycles = 0;

    QueryThreadCycleTime(GetCurrentThread(), &cycles);
    return port::Perf{0, cycles};
}

} // namespace port
#endif
