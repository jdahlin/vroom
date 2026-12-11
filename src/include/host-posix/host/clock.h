#ifndef VCC_HOST_CLOCK_H
#define VCC_HOST_CLOCK_H
/* port/clock.h for POSIX: clock_gettime(CLOCK_MONOTONIC). */
#include <time.h>

namespace port
{

inline double clock_seconds()
{
    timespec t{};

    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<double>(t.tv_sec) +
           static_cast<double>(t.tv_nsec) * 1e-9;
}

} // namespace port
#endif
