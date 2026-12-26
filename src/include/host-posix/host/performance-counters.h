#ifndef VCC_HOST_PERFORMANCE_COUNTERS_H
#define VCC_HOST_PERFORMANCE_COUNTERS_H
/* port::performance_now() for POSIX: XNU's thread_selfcounts on macOS, perf_event_open on Linux. */
#include "port/fd.h"
#include "common/literal.h"
#include "port/performance-counters.h"
#include <array>
#include <stdint.h>

namespace port
{

#ifdef __APPLE__
} // namespace port
#include <sys/syscall.h>
namespace port
{
} // namespace port
namespace port
{

static inline port::Perf performance_now()
{
    std::array<uint64_t, 2> c{};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    syscall(SYS_thread_selfcounts, 1, c.data(),
            sizeof(c)); /* 1: THSC_CPI, {instructions, cycles} */
#pragma clang diagnostic pop
    return port::Perf{c[0], c[1]};
}
#elif defined(__linux__)
} // namespace port
#include <linux/perf_event.h>
namespace port
{
} // namespace port
#include <pthread.h>
#include "port/sync.h"
namespace port
{
} // namespace port
#include <string.h>
namespace port
{
} // namespace port
#include <sys/syscall.h>
namespace port
{
} // namespace port
namespace port
{

/* Linux: one counter group per calling thread.  Keep both descriptors until
 * thread exit; closing only the leader does not close the group's members. */
struct PerformanceLinuxGroup {
    int leader, cycles;
};

static pthread_key_t performance_linux_key;
static port::Once performance_linux_once = PORT_ONCE_INIT;
static int performance_linux_key_error;

static void performance_linux_close(void *p)
{
    auto *g = static_cast<port::PerformanceLinuxGroup *>(p);

    if (g->cycles >= 0)
        port::file_close(g->cycles);
    if (g->leader >= 0)
        port::file_close(g->leader);
}

static void performance_linux_key_init()
{
    port::performance_linux_key_error = pthread_key_create(
        &port::performance_linux_key, port::performance_linux_close);
}

static inline port::Perf performance_now()
{
    static __thread port::PerformanceLinuxGroup g = {.leader = -2,
                                                     .cycles = -1};

    if (g.leader == -2) {
        perf_event_attr a{};

        g.leader = -1;
        port::once(&port::performance_linux_once,
                   port::performance_linux_key_init);
        if (port::performance_linux_key_error ||
            pthread_setspecific(port::performance_linux_key, &g))
            return VCC_LITERAL(port::Perf, 0, 0);
        a.size = sizeof a;
        a.type = PERF_TYPE_HARDWARE;
        a.config = PERF_COUNT_HW_INSTRUCTIONS;
        a.exclude_kernel = a.exclude_hv = 1;
        a.read_format = PERF_FORMAT_GROUP | PERF_FORMAT_TOTAL_TIME_ENABLED |
                        PERF_FORMAT_TOTAL_TIME_RUNNING;
        g.leader = static_cast<int>(
            syscall(SYS_perf_event_open, &a, 0, -1, -1, PERF_FLAG_FD_CLOEXEC));
        if (g.leader >= 0) {
            a.config = PERF_COUNT_HW_CPU_CYCLES;
            g.cycles =
                static_cast<int>(syscall(SYS_perf_event_open, &a, 0, -1,
                                         g.leader, PERF_FLAG_FD_CLOEXEC));
            if (g.cycles < 0) {
                port::file_close(g.leader);
                g.leader = -1;
            }
        }
    }
    /* nr, time enabled, time running, instructions, cycles */
    std::array<uint64_t, 5> v{};

    if (g.leader < 0 || port::file_read_bytes(g.leader, v.data(), sizeof v) !=
                            static_cast<ptrdiff_t>(sizeof v))
        return VCC_LITERAL(port::Perf, 0, 0);
    return VCC_LITERAL(port::Perf, v[3], v[4], v[1], v[2]);
}

#else
static inline port::Perf performance_now()
{
    return port::Perf{0, 0};
}
#endif

} // namespace port
#endif
