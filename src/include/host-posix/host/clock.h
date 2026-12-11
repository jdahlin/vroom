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

/* seconds since the epoch (wall clock) */
inline double wall_seconds()
{
    timespec ts = {};

    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<double>(ts.tv_sec) +
           static_cast<double>(ts.tv_nsec) * 1e-9;
}

} // namespace port
#endif
