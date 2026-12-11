#ifndef VCC_HOST_CPUS_H
#define VCC_HOST_CPUS_H
/* port/task.h's machine probe for Windows: the processors this process may use (no hybrid-core split is read). */
#include "port/task.h"
#include <windows.h>

namespace port::host
{

inline port::TaskCpus cpus_probe()
{
    port::TaskCpus c = {.performance = 0, .efficiency = 0, .granted = 0};

    c.granted = static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    if (c.granted <= 0)
        c.granted = 4;
    c.performance = c.granted;
    return c;
}

} // namespace port::host
#endif
