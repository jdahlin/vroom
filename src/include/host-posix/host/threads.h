#ifndef VCC_HOST_THREADS_H
#define VCC_HOST_THREADS_H
/*
 * The host's threads and locks, POSIX: port/sync.h is the interface, this is
 * one of its two implementations (include/host-windows/host/threads.h is the
 * other; CMake puts the right directory on the include path).  Everything is
 * a thin inline wrapper, so a lock costs what pthread's costs.
 */
#include <pthread.h>
#include <sched.h>
#ifdef __APPLE__
#include <pthread/qos.h>
#endif
#ifdef __GLIBC__
#include <bit>
#include <dlfcn.h>
#endif
#include <stddef.h>
#include <unistd.h>

namespace port::host
{

using Mutex = pthread_mutex_t;
using Cond = pthread_cond_t;
using Once = pthread_once_t;
using Thread = pthread_t;

#define HOST_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
#define HOST_COND_INIT PTHREAD_COND_INITIALIZER
#define HOST_ONCE_INIT PTHREAD_ONCE_INIT

inline void mutex_init(Mutex *m)
{
    pthread_mutex_init(m, nullptr);
}
inline void mutex_destroy(Mutex *m)
{
    pthread_mutex_destroy(m);
}
inline void mutex_lock(Mutex *m)
{
    pthread_mutex_lock(m);
}
inline bool mutex_trylock(Mutex *m)
{
    return pthread_mutex_trylock(m) == 0;
}
inline void mutex_unlock(Mutex *m)
{
    pthread_mutex_unlock(m);
}

inline void cond_init(Cond *c)
{
    pthread_cond_init(c, nullptr);
}
inline void cond_destroy(Cond *c)
{
    pthread_cond_destroy(c);
}
inline void cond_signal(Cond *c)
{
    pthread_cond_signal(c);
}
inline void cond_broadcast(Cond *c)
{
    pthread_cond_broadcast(c);
}
inline void cond_wait(Cond *c, Mutex *m)
{
    pthread_cond_wait(c, m);
}

inline void once(Once *o, void (*fn)())
{
    pthread_once(o, fn);
}

/* What the C library takes of a thread's stack for itself.  glibc puts the
   program's thread-local data there (256 KiB of it where the whole compiler is
   linked in) and refuses a stack that is smaller; musl and macOS add it */
inline size_t thread_stack_overhead(const pthread_attr_t *attributes)
{
#ifdef __GLIBC__
    /* (exported, declared in no header) */
    using MinimumStack = size_t (*)(const pthread_attr_t *);
    if (auto minimum = std::bit_cast<MinimumStack>(
            dlsym(RTLD_DEFAULT, "__pthread_get_minstack")))
        return minimum(attributes);
#endif
    (void)attributes;
    return 0;
}

/* A thread running fn(arg) with a stack of stack_size bytes (0: the default);
   detached: nobody joins it.  False when it cannot be created. */
inline bool thread_start(Thread *t, size_t stack_size, bool detached,
                         void *(*fn)(void *), void *arg)
{
    pthread_attr_t at;
    pthread_attr_init(&at);
    if (stack_size)
        pthread_attr_setstacksize(&at, stack_size + thread_stack_overhead(&at));
    if (detached)
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(t, &at, fn, arg);
    pthread_attr_destroy(&at);
    return rc == 0;
}
inline void thread_prefer_interactive()
{
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
}
inline void thread_yield()
{
    sched_yield();
}
inline bool thread_join(Thread t)
{
    return pthread_join(t, nullptr) == 0;
}
inline void thread_detach(Thread t)
{
    pthread_detach(t);
}
inline unsigned online_cpus()
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 0)
        return 0;
    return static_cast<unsigned>(n);
}

} // namespace port::host
#endif
