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

} // namespace port
#endif
