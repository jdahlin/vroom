#ifndef VCC_HOST_RESOURCES_H
#define VCC_HOST_RESOURCES_H
/* port::resource_usage() for POSIX: getrusage. */
#include <sys/resource.h>

namespace port
{

inline ResourceUsage resource_usage()
{
    rusage ru{};

    getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
    const uint64_t resident_unit = 1; /* bytes */
#else
    const uint64_t resident_unit = 1024; /* kilobytes */
#endif
    return ResourceUsage{
        .user_seconds = static_cast<double>(ru.ru_utime.tv_sec) +
                        static_cast<double>(ru.ru_utime.tv_usec) * 1e-6,
        .system_seconds = static_cast<double>(ru.ru_stime.tv_sec) +
                          static_cast<double>(ru.ru_stime.tv_usec) * 1e-6,
        .minor_faults = static_cast<uint64_t>(ru.ru_minflt),
        .peak_resident_bytes =
            static_cast<uint64_t>(ru.ru_maxrss) * resident_unit};
}

} // namespace port
#endif
