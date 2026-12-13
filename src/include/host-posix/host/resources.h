#ifndef VCC_HOST_RESOURCES_H
#define VCC_HOST_RESOURCES_H
/* port::resource_usage() for POSIX: getrusage. */
#include <algorithm>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#else
#include <stdio.h>
#endif
#include <stddef.h>
#include <sys/resource.h>
#include <time.h>

namespace port
{

/* resident memory now: the mach task's on macOS, /proc/self/statm elsewhere (glibc and musl) */
inline uint64_t resident_bytes_now()
{
#ifdef __APPLE__
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;

    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS)
        return 0;
    return info.resident_size;
#else
    long total = 0, resident = 0;
    FILE *f = fopen("/proc/self/statm", "r");

    if (!f)
        return 0;
    if (fscanf(f, "%ld %ld", &total, &resident) != 2)
        resident = 0;
    fclose(f);
    return static_cast<uint64_t>(resident) *
           static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
#endif
}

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
            static_cast<uint64_t>(ru.ru_maxrss) * resident_unit,
        .resident_bytes = resident_bytes_now()};
}

inline double thread_cpu_seconds()
{
    timespec ts{};

    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<double>(ts.tv_sec) +
           static_cast<double>(ts.tv_nsec) * 1e-9;
}

/* the soft stack limit raised to at least bytes where the host allows it (a thread's stack is chosen at its start) */
inline void stack_limit_raise(size_t bytes)
{
    rlimit limit = {};

    if (getrlimit(RLIMIT_STACK, &limit) || limit.rlim_cur >= bytes)
        return;
    limit.rlim_cur = std::min<rlim_t>(bytes, limit.rlim_max);
    setrlimit(RLIMIT_STACK, &limit);
}

/* the running executable's path; false if unknown */
inline bool executable_path(char *out, size_t cap)
{
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);

    if (n <= 0)
        return false;
    out[n] = 0;
    return true;
}

} // namespace port
#endif
