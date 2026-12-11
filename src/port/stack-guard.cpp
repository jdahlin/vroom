/*
 * The per-thread stack limit behind vstack_guard_low() (stack-guard.h).
 */
#include <stddef.h>
#include <pthread.h>
#include "port/fd.h"
#include "port/stack-guard.h"

namespace port
{
#ifndef __APPLE__
} // namespace port
namespace port
{
} // namespace port
#include <stdlib.h>
namespace port
{
} // namespace port
#include <string.h>
namespace port
{
} // namespace port
#include <sys/resource.h>
namespace port
{
} // namespace port
namespace port
{

/* the main thread's lowest stack address, 0 if unknown: the end of the
   [stack] line of /proc/self/maps less RLIMIT_STACK, as glibc's
   pthread_getattr_np computes it, without its sscanf of every line before
   (port/reserve.h's ranges make hundreds of them) */
static uintptr_t stack_main_low()
{
    rlimit rl;
    if (getrlimit(RLIMIT_STACK, &rl) || rl.rlim_cur == RLIM_INFINITY)
        return 0;
    int fd = port::file_open("/proc/self/maps",
                             port::OPEN_READ | port::OPEN_CLOEXEC);
    if (fd < 0)
        return 0;
    /* lines may straddle reads: keep the last partial line */
    char b[8192];
    size_t have = 0;
    uintptr_t end = 0;
    for (;;) {
        ptrdiff_t r = port::file_read_bytes(fd, b + have, sizeof b - 1 - have);
        if (r <= 0)
            break;
        have += static_cast<size_t>(r);
        b[have] = 0;
        char *at = strstr(b, "[stack]");
        if (at) {
            char *line = at;
            while (line > b && line[-1] != '\n')
                line--;
            char *dash = strchr(line, '-');
            if (dash)
                end = static_cast<uintptr_t>(strtoull(dash + 1, nullptr, 16));
            break;
        }
        char *last = strrchr(b, '\n');
        if (!last) {
            have = 0;
            continue;
        }
        size_t keep = have - static_cast<size_t>(last + 1 - b);
        memmove(b, last + 1, keep);
        have = keep;
    }
    port::file_close(fd);
    if (!end || end < rl.rlim_cur)
        return 0;
    return end - rl.rlim_cur;
}
#endif

thread_local uintptr_t stack_guard_limit;

void stack_guard_init()
{
    pthread_t t = pthread_self();
    uintptr_t lo;
#ifdef __APPLE__
    lo = (uintptr_t)pthread_get_stackaddr_np(t) - pthread_get_stacksize_np(t);
#else
    pthread_attr_t a;
    void *addr;
    size_t sz;

    if (port::process_id() == gettid()) {
        lo = port::stack_main_low();
        if (lo) {
            port::stack_guard_limit = lo + VSTACK_GUARD_RESERVE;
            return;
        }
    }
    if (pthread_getattr_np(t, &a)) {
        port::stack_guard_limit = 1; /* unknown: never low */
        return;
    }
    pthread_attr_getstack(&a, &addr, &sz);
    pthread_attr_destroy(&a);
    lo = reinterpret_cast<uintptr_t>(addr);
#endif
    port::stack_guard_limit = lo + VSTACK_GUARD_RESERVE;
}

} // namespace port
