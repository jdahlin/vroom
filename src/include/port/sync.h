#ifndef VCC_PORT_SYNC_H
#define VCC_PORT_SYNC_H
/*
 * Locks, condition variables, one-time initialization and raw threads of the
 * host.  The types and the calls are the host's own (<host/threads.h>: POSIX
 * or Windows, chosen by the include path, no #ifdef); this header names them
 * once for the whole tree, as pthread names do.  Code that wants a thread with
 * a callable uses port/thread.h; jobs use the pool (port/task.h).
 */
#include <host/threads.h>

namespace port
{

struct Mutex {
    host::Mutex h;
};
struct Cond {
    host::Cond h;
};
struct Once {
    host::Once h;
};
struct Thread {
    host::Thread h;
};

/* static initializers: `static port::Mutex mu = PORT_MUTEX_INIT;` */
#define PORT_MUTEX_INIT {HOST_MUTEX_INIT}
#define PORT_COND_INIT {HOST_COND_INIT}
#define PORT_ONCE_INIT {HOST_ONCE_INIT}

inline void mutex_init(Mutex *m)
{
    host::mutex_init(&m->h);
}
inline void mutex_destroy(Mutex *m)
{
    host::mutex_destroy(&m->h);
}
inline void mutex_lock(Mutex *m)
{
    host::mutex_lock(&m->h);
}
inline bool mutex_trylock(Mutex *m)
{
    return host::mutex_trylock(&m->h);
}
inline void mutex_unlock(Mutex *m)
{
    host::mutex_unlock(&m->h);
}

inline void cond_init(Cond *c)
{
    host::cond_init(&c->h);
}
inline void cond_destroy(Cond *c)
{
    host::cond_destroy(&c->h);
}
inline void cond_signal(Cond *c)
{
    host::cond_signal(&c->h);
}
inline void cond_broadcast(Cond *c)
{
    host::cond_broadcast(&c->h);
}
inline void cond_wait(Cond *c, Mutex *m)
{
    host::cond_wait(&c->h, &m->h);
}

/* fn runs once, in the first caller; the others wait for it */
inline void once(Once *o, void (*fn)())
{
    host::once(&o->h, fn);
}

inline bool thread_start(Thread *t, size_t stack_size, bool detached,
                         void *(*fn)(void *), void *arg)
{
    return host::thread_start(&t->h, stack_size, detached, fn, arg);
}
inline bool thread_join(Thread t)
{
    return host::thread_join(t.h);
}
inline void thread_detach(Thread t)
{
    host::thread_detach(t.h);
}
/* ask the scheduler for interactive latency for this thread (macOS QoS; elsewhere nothing) */
inline void thread_prefer_interactive()
{
    host::thread_prefer_interactive();
}
/* give the CPU to another runnable thread */
inline void thread_yield()
{
    host::thread_yield();
}
inline unsigned online_cpus()
{
    return host::online_cpus();
}

} // namespace port
#endif
