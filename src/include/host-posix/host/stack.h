#ifndef VCC_HOST_STACK_H
#define VCC_HOST_STACK_H
/* The thread's stack bounds, POSIX: port::host::stack_low() is the lowest address the calling thread's
   stack may grow to (0 if unknown); main_stack_size() the main thread's limit. */
#include "port/cpu.h"
#include "port/fd.h"
#include "port/sync.h"
#include <array>
#include <bit>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif

namespace port::host
{

#ifndef __APPLE__
/* the main thread's lowest stack address, 0 if unknown: the end of the
   [stack] line of /proc/self/maps less RLIMIT_STACK, as glibc's
   pthread_getattr_np computes it, without its sscanf of every line before
   (port/reserve.h's ranges make hundreds of them) */
inline uintptr_t stack_main_low()
{
    rlimit rl = {};
    if (getrlimit(RLIMIT_STACK, &rl) || rl.rlim_cur == RLIM_INFINITY)
        return 0;
    int fd = port::file_open_read("/proc/self/maps");
    if (fd < 0)
        return 0;
    /* lines may straddle reads: keep the last partial line */
    std::array<char, 8192> b{};
    size_t have = 0;
    uintptr_t end = 0;
    for (;;) {
        ptrdiff_t r =
            port::file_read_bytes(fd, b.data() + have, b.size() - 1 - have);
        if (r <= 0)
            break;
        have += static_cast<size_t>(r);
        b[have] = 0;
        char *at = strstr(b.data(), "[stack]");
        if (at) {
            char *line = at;
            while (line > b.data() && line[-1] != '\n')
                line--;
            char *dash = strchr(line, '-');
            if (dash)
                end = static_cast<uintptr_t>(strtoull(dash + 1, nullptr, 16));
            break;
        }
        char *last = strrchr(b.data(), '\n');
        if (!last) {
            have = 0;
            continue;
        }
        size_t keep = have - static_cast<size_t>(last + 1 - b.data());
        memmove(b.data(), last + 1, keep);
        have = keep;
    }
    port::file_close(fd);
    if (!end || end < rl.rlim_cur)
        return 0;
    /* (Valgrind runs the program on a stack of its own, and the line is its) */
    auto here = reinterpret_cast<uintptr_t>(port::frame_address());
    if (here >= end || here < end - rl.rlim_cur)
        return 0;
    return end - rl.rlim_cur;
}
#endif

inline uintptr_t stack_low()
{
    pthread_t t = pthread_self();
#ifdef __APPLE__
    return reinterpret_cast<uintptr_t>(pthread_get_stackaddr_np(t)) -
           pthread_get_stacksize_np(t);
#else
    pthread_attr_t a = {};
    void *addr = nullptr;
    size_t sz = 0;

    if (port::process_id() == static_cast<int>(syscall(SYS_gettid))) {
        uintptr_t lo = stack_main_low();
        if (lo)
            return lo;
    }
    if (pthread_getattr_np(t, &a))
        return 0;
    pthread_attr_getstack(&a, &addr, &sz);
    pthread_attr_destroy(&a);
    return std::bit_cast<uintptr_t>(addr);
#endif
}

/* the main thread's stack: its rlimit (8 MB by default), at least 1 MB */
inline size_t main_stack_size()
{
    rlimit rl = {};
    size_t s = static_cast<size_t>(8) << 20;

    if (!getrlimit(RLIMIT_STACK, &rl) && rl.rlim_cur != RLIM_INFINITY &&
        rl.rlim_cur > 0) {
        if (rl.rlim_cur > (static_cast<rlim_t>(1) << 30)) {
            s = static_cast<size_t>(1) << 30;
        } else {
            s = static_cast<size_t>(rl.rlim_cur);
        }
    }
    if (s < (static_cast<size_t>(1) << 20)) {
        return static_cast<size_t>(1) << 20;
    }
    return s;
}

} // namespace port::host
#endif
