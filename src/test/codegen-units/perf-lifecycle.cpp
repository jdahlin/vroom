/*
 * Linux performance-counter descriptor lifecycle with the perf syscalls mocked: every descriptor a
 * thread opens is closed when the thread ends, also when opening the second member of the group
 * fails (port/performance-counters.h; was bench/vperf-test.py).
 */
#if !defined(__linux__)
int main()
{
    return 0;
}
#else
#define _GNU_SOURCE
#include <assert.h>
#include <atomic>
#include <linux/perf_event.h>
#include <pthread.h>
#include <stdarg.h>
#include <unistd.h>

namespace
{
std::atomic<int> opened, closed;
thread_local int calls;
int fail_member;

long fake_syscall(long nr, ...)
{
    va_list ap;
    va_start(ap, nr);
    (void)va_arg(ap, void *);
    (void)va_arg(ap, int);
    (void)va_arg(ap, int);
    (void)va_arg(ap, int);
    assert(va_arg(ap, int) == PERF_FLAG_FD_CLOEXEC);
    va_end(ap);
    if (++calls == 2 && fail_member)
        return -1;
    return opened.fetch_add(1) + 100;
}

int fake_close(int fd)
{
    assert(fd >= 100);
    closed.fetch_add(1);
    return 0;
}

ssize_t fake_read(int, void *p, size_t n)
{
    auto *v = static_cast<unsigned long long *>(p);
    /* nr, time enabled, time running, instructions, cycles */
    v[0] = 2;
    v[1] = 1000;
    v[2] = 1000;
    v[3] = 10;
    v[4] = 20;
    return static_cast<ssize_t>(n);
}

} // namespace

#define syscall fake_syscall
#define close fake_close
#define read fake_read
#include "port/performance-counters.h"

namespace
{
void *worker(void *)
{
    port::Perf v = port::performance_now();
    int expected = 10;
    if (fail_member)
        expected = 0;
    assert(v.ins == expected);
    port::performance_now();
    return nullptr;
}
} // namespace

int main()
{
    for (fail_member = 0; fail_member < 2; fail_member++)
        for (int i = 0; i < 20; i++) {
            pthread_t t{};
            assert(!pthread_create(&t, nullptr, worker, nullptr));
            pthread_join(t, nullptr);
            assert(opened == closed);
        }
    return 0;
}
#endif
