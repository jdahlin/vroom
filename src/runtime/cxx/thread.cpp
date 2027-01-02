// Clocks, locks and threads: where a thread waits in the kernel.  Linux.
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <sys/syscall.h>
#include <thread>
#include <time.h>
#include <unistd.h>

namespace std
{
inline namespace __v1
{

static long now(clockid_t clock)
{
    timespec t;
    clock_gettime(clock, &t);
    return t.tv_sec * 1000000000 + t.tv_nsec;
}
chrono::system_clock::time_point chrono::system_clock::now() noexcept
{
    return time_point(duration(__v1::now(CLOCK_REALTIME)));
}
chrono::steady_clock::time_point chrono::steady_clock::now() noexcept
{
    return time_point(duration(__v1::now(CLOCK_MONOTONIC)));
}

// ---- a word that threads wait for ----

bool __wait_word(unsigned *p, unsigned old, long ns) noexcept
{
    timespec t{ns / 1000000000, ns % 1000000000};
    return !(syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, old,
                     ns < 0 ? nullptr : &t, nullptr, 0) == -1 &&
             errno == ETIMEDOUT);
}
void __wake_word(unsigned *p, bool all) noexcept
{
    syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, all ? INT_MAX : 1, nullptr,
            nullptr, 0);
}

// [atomics.wait]: an atomic of any size waits for a word that its address chooses
namespace
{
struct alignas(64) Place {
    unsigned changes;
    unsigned waits;
};
} // namespace
static constinit Place places[64];
static Place &place_of(const volatile void *p)
{
    const size_t address = reinterpret_cast<size_t>(p);
    return places[(address >> 3 ^ address >> 12) % 64];
}
static bool same(const volatile void *p, const void *old, size_t n)
{
    switch (n) {
    case 1:
        return __atomic_load_n(static_cast<const volatile char *>(p),
                               __ATOMIC_SEQ_CST) ==
               *static_cast<const char *>(old);
    case 2: {
        short v = __atomic_load_n(static_cast<const volatile short *>(p),
                                  __ATOMIC_SEQ_CST);
        return !__builtin_memcmp(&v, old, 2);
    }
    case 4: {
        int v = __atomic_load_n(static_cast<const volatile int *>(p),
                                __ATOMIC_SEQ_CST);
        return !__builtin_memcmp(&v, old, 4);
    }
    case 8: {
        long v = __atomic_load_n(static_cast<const volatile long *>(p),
                                 __ATOMIC_SEQ_CST);
        return !__builtin_memcmp(&v, old, 8);
    }
    }
    return !__builtin_memcmp(const_cast<const void *>(p), old, n);
}
void __wait_while(const volatile void *p, const void *old, size_t n) noexcept
{
    Place &place = place_of(p);
    __atomic_fetch_add(&place.waits, 1, __ATOMIC_SEQ_CST);
    const unsigned changes = __atomic_load_n(&place.changes, __ATOMIC_SEQ_CST);
    if (same(p, old, n))
        __wait_word(&place.changes, changes, -1);
    __atomic_fetch_sub(&place.waits, 1, __ATOMIC_RELEASE);
}
// (all of them: others can wait for the same word)
void __wake(const volatile void *p, bool) noexcept
{
    Place &place = place_of(p);
    __atomic_fetch_add(&place.changes, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&place.waits, __ATOMIC_SEQ_CST))
        __wake_word(&place.changes, true);
}

// ---- mutexes ----

static void pause()
{
#if defined(__x86_64__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ volatile("yield");
#endif
}
void mutex::__wait() noexcept
{
    // most locks are held for less time than a call to the kernel takes
    for (int i = 0; i < 100; ++i) {
        if (__atomic_load_n(&__w, __ATOMIC_RELAXED) == 0 && try_lock())
            return;
        pause();
    }
    while (__atomic_exchange_n(&__w, 2, __ATOMIC_ACQUIRE))
        __wait_word(&__w, 2, -1);
}
bool mutex::__try_for(long ns) noexcept
{
    if (try_lock())
        return true;
    if (!ns)
        return false;
    while (__atomic_exchange_n(&__w, 2, __ATOMIC_ACQUIRE))
        if (!__wait_word(&__w, 2, ns))
            return __atomic_exchange_n(&__w, 2, __ATOMIC_ACQUIRE) == 0;
    return true;
}

bool shared_mutex::__wait(bool shared, long ns) noexcept
{
    for (int i = 0; i < 100; ++i) {
        if (shared ? try_lock_shared() : try_lock())
            return true;
        pause();
    }
    const long end = ns < 0 ? 0 : now(CLOCK_MONOTONIC) + ns;
    unsigned w = __atomic_load_n(&__w, __ATOMIC_RELAXED);
    for (;;) {
        // a reader goes before nobody who waits, so that writers get their turn
        if (!w || (shared && !(w & (__writer | __waits)))) {
            if (__atomic_compare_exchange_n(&__w, &w, shared ? w + 1 : __writer,
                                            true, __ATOMIC_ACQUIRE,
                                            __ATOMIC_RELAXED))
                return true;
            continue;
        }
        if (!(w & __waits) &&
            !__atomic_compare_exchange_n(&__w, &w, w | __waits, true,
                                         __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            continue;
        long left = -1;
        if (ns >= 0) {
            left = end - now(CLOCK_MONOTONIC);
            if (left <= 0) {
                // (readers wait behind a writer, which gives up here: those
                // that still wait say so again)
                __atomic_fetch_and(&__w, ~__waits, __ATOMIC_RELAXED);
                __wake_word(&__w, true);
                return false;
            }
        }
        __wait_word(&__w, w | __waits, left);
        w = __atomic_load_n(&__w, __ATOMIC_RELAXED);
    }
}
// the last reader has gone, and somebody waits
void shared_mutex::__wake_all() noexcept
{
    unsigned w = __waits;
    if (__atomic_compare_exchange_n(&__w, &w, 0, false, __ATOMIC_RELAXED,
                                    __ATOMIC_RELAXED))
        __wake_word(&__w, true);
}

bool once_flag::__begin() noexcept
{
    unsigned w = 0;
    while (!__atomic_compare_exchange_n(&__w, &w, 1, false, __ATOMIC_ACQUIRE,
                                        __ATOMIC_ACQUIRE)) {
        if (w == 3)
            return false;
        if (w == 2 ||
            __atomic_compare_exchange_n(&__w, &w, 2, false, __ATOMIC_RELAXED,
                                        __ATOMIC_RELAXED))
            __wait_word(&__w, 2, -1);
        w = 0;
    }
    return true;
}
void once_flag::__end(bool done) noexcept
{
    if (__atomic_exchange_n(&__w, done ? 3 : 0, __ATOMIC_RELEASE) == 2)
        __wake_word(&__w, true);
}

// ---- condition_variable ----

// Each who waits is in a queue, with a word of its own to sleep on, so that
// notify_one() lets go the one that came first and nobody else returns.
struct condition_variable::__waiter {
    __waiter *before = nullptr;
    __waiter *after = nullptr;
    unsigned notified = 0;
};
// The lock of a queue is not in the condition_variable: a program can destroy
// that as soon as all who wait are notified ([thread.condition.condvar]/5), when
// one whose time ended may still have to ask whether it was.
namespace
{
struct alignas(64) QueueLock {
    mutex held;
};
} // namespace
static constinit QueueLock queue_locks[64];
static mutex &queue_lock_of(const condition_variable *c)
{
    const size_t address = reinterpret_cast<size_t>(c);
    return queue_locks[(address >> 3 ^ address >> 12) % 64].held;
}
void condition_variable::__add(__waiter &w) noexcept
{
    w.before = __last;
    (__last ? __last->after : __first) = &w;
    __last = &w;
}
void condition_variable::__remove(__waiter &w) noexcept
{
    (w.before ? w.before->after : __first) = w.after;
    (w.after ? w.after->before : __last) = w.before;
}
bool condition_variable::__wait(mutex &m, long ns) noexcept
{
    const long end = ns < 0 ? 0 : now(CLOCK_MONOTONIC) + ns;
    mutex &queue = queue_lock_of(this);
    __waiter w;
    {
        lock_guard<mutex> l(queue);
        __add(w);
    }
    m.unlock();
    bool in_time = true;
    while (in_time && !__atomic_load_n(&w.notified, __ATOMIC_ACQUIRE)) {
        const long left = ns < 0 ? -1 : end - now(CLOCK_MONOTONIC);
        if (ns < 0 || left > 0) {
            __wait_word(&w.notified, 0, left);
            continue;
        }
        lock_guard<mutex> l(queue);
        in_time = w.notified;
        if (!in_time)
            __remove(w);
    }
    m.lock();
    return in_time;
}
// A waiter can return, and its __waiter be gone, as soon as `notified` is set:
// only the word's address is used after that, and to wake nobody does no harm.
// (Who is in the queue before the notification is seen without the lock: it was
// put there before it unlocked the mutex that the notified change is made under.)
void condition_variable::notify_one() noexcept
{
    if (!__atomic_load_n(&__first, __ATOMIC_ACQUIRE))
        return;
    unsigned *word = nullptr;
    {
        lock_guard<mutex> l(queue_lock_of(this));
        if (__waiter *const w = __first) {
            __remove(*w);
            word = &w->notified;
            __atomic_store_n(word, 1, __ATOMIC_RELEASE);
        }
    }
    if (word)
        __wake_word(word, false);
}
void condition_variable::notify_all() noexcept
{
    if (!__atomic_load_n(&__first, __ATOMIC_ACQUIRE))
        return;
    lock_guard<mutex> l(queue_lock_of(this));
    __waiter *w = __first;
    __first = __last = nullptr;
    while (w) {
        __waiter *const after = w->after;
        unsigned *const word = &w->notified;
        __atomic_store_n(word, 1, __ATOMIC_RELEASE);
        __wake_word(word, false);
        w = after;
    }
}

// ---- threads ----

unsigned long __this_thread() noexcept
{
    return pthread_self();
}
extern "C" {
static void *run_thread(
    void *
        p) noexcept // ([thread.thread.constr]/6: an exception ends the program)
{
    auto *start = static_cast<__thread_start *>(p);
    start->__run(start);
    return nullptr;
}
}
void thread::__start(__thread_start *start)
{
    pthread_t t;
    if (const int e = pthread_create(&t, nullptr, run_thread, start))
        __throw_system_error(e, "thread");
    __t = id(t);
}
void thread::join()
{
    if (!joinable())
        __throw_system_error(EINVAL, "thread::join");
    if (const int e = pthread_join(__t.__t, nullptr))
        __throw_system_error(e, "thread::join");
    __t = id();
}
void thread::detach()
{
    if (!joinable())
        __throw_system_error(EINVAL, "thread::detach");
    pthread_detach(__t.__t);
    __t = id();
}
unsigned thread::hardware_concurrency() noexcept
{
    cpu_set_t set;
    if (sched_getaffinity(0, sizeof set, &set))
        return 0;
    return static_cast<unsigned>(CPU_COUNT(&set));
}
void this_thread::yield() noexcept
{
    sched_yield();
}
void this_thread::__sleep(long ns) noexcept
{
    timespec t{ns / 1000000000, ns % 1000000000};
    while (nanosleep(&t, &t) == -1 && errno == EINTR) {
    }
}

} // namespace __v1
} // namespace std
