#ifndef VCC_HOST_CPUS_H
#define VCC_HOST_CPUS_H
/* port/task.h's machine probe for POSIX: macOS hw.perflevel*, Linux affinity and cgroup quota. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_getaffinity, CPU_COUNT */
#endif
#include "port/task.h"
#include <array>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace port::host
{

#ifdef __linux__
/* the cgroup's CPU quota rounded up, 0 if none: v2 cpu.max, then v1 */
inline int cgroup_quota()
{
    FILE *f = nullptr;
    long long q = -1, p = 0;

    if ((f = fopen("/sys/fs/cgroup/cpu.max", "r"))) {
        std::array<char, 32> word{};

        if (fscanf(f, "%31s %lld", word.data(), &p) == 2 &&
            strcmp(word.data(), "max"))
            q = atoll(word.data());
        fclose(f);
    } else {
        static constexpr std::array<const char *, 2> dirs = {
            "/sys/fs/cgroup/cpu", "/sys/fs/cgroup/cpu,cpuacct"};

        for (size_t d = 0; d < dirs.size() && q < 0; d++) {
            std::array<char, 96> path{};

            snprintf(path.data(), sizeof path, "%s/cpu.cfs_quota_us", dirs[d]);
            if (!(f = fopen(path.data(), "r")))
                continue;
            if (fscanf(f, "%lld", &q) != 1)
                q = -1;
            fclose(f);
            snprintf(path.data(), sizeof path, "%s/cpu.cfs_period_us", dirs[d]);
            if ((f = fopen(path.data(), "r"))) {
                if (fscanf(f, "%lld", &p) != 1)
                    p = 0;
                fclose(f);
            }
        }
    }
    if (q <= 0 || p <= 0)
        return 0;
    return static_cast<int>((q + p - 1) / p);
}
#endif

inline port::TaskCpus cpus_probe()
{
    port::TaskCpus c = {.performance = 0, .efficiency = 0, .granted = 0};
#ifdef __APPLE__
    int v = 0;
    size_t len = sizeof v;

    if (!sysctlbyname("hw.perflevel0.physicalcpu", &v, &len, nullptr, 0) &&
        v > 0)
        c.performance = v;
    len = sizeof v;
    if (!sysctlbyname("hw.perflevel1.physicalcpu", &v, &len, nullptr, 0) &&
        v > 0)
        c.efficiency = v;
    len = sizeof v;
    if (!sysctlbyname("hw.activecpu", &v, &len, nullptr, 0) && v > 0)
        c.granted = v;
#elif defined(__linux__)
    {
        cpu_set_t set = {};
        int quota = cgroup_quota();

        if (!sched_getaffinity(0, sizeof set, &set))
            c.granted = CPU_COUNT(&set);
        if (quota > 0 && (c.granted <= 0 || quota < c.granted))
            c.granted = quota;
    }
#endif
    if (c.granted <= 0)
        c.granted = static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));
    if (c.granted <= 0)
        c.granted = 4;
    if (c.efficiency >= c.granted)
        c.efficiency = 0;
    if (c.performance <= 0 || c.performance > c.granted)
        c.performance = c.granted - c.efficiency;
    return c;
}

} // namespace port::host
#endif
