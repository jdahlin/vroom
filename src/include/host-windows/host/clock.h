#ifndef VCC_HOST_CLOCK_H
#define VCC_HOST_CLOCK_H
/* port/clock.h for Windows: the performance counter. */
#include <windows.h>

namespace port
{

inline double clock_seconds()
{
    LARGE_INTEGER frequency, now;

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) /
           static_cast<double>(frequency.QuadPart);
}

/* seconds since the epoch (wall clock) */
inline double wall_seconds()
{
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    uint64_t t =
        (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;

    return static_cast<double>(t - 116444736000000000ull) * 1e-7;
}

} // namespace port
#endif
