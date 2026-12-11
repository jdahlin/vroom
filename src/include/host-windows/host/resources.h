#ifndef VCC_HOST_RESOURCES_H
#define VCC_HOST_RESOURCES_H
/* port::resource_usage() for Windows: GetProcessTimes and the process memory counters. */
#include <windows.h>
#include <psapi.h>

namespace port
{

inline double resource_filetime_seconds(FILETIME t)
{
    ULARGE_INTEGER v;

    v.LowPart = t.dwLowDateTime;
    v.HighPart = t.dwHighDateTime;
    return static_cast<double>(v.QuadPart) * 1e-7;
}

inline ResourceUsage resource_usage()
{
    FILETIME created, exited, kernel, user;
    PROCESS_MEMORY_COUNTERS counters{};

    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters);
    return ResourceUsage{.user_seconds = resource_filetime_seconds(user),
                         .system_seconds = resource_filetime_seconds(kernel),
                         .minor_faults = counters.PageFaultCount,
                         .peak_resident_bytes = counters.PeakWorkingSetSize};
}

inline double thread_cpu_seconds()
{
    FILETIME created, exited, kernel, user;

    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user);
    return resource_filetime_seconds(kernel) + resource_filetime_seconds(user);
}

} // namespace port
#endif
