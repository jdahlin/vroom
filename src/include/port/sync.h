#ifndef VCC_PORT_SYNC_H
#define VCC_PORT_SYNC_H
/*
 * Locks, condition variables, one-time initialization and raw threads of the
 * host.  The types and the calls are the host's own (<host/threads.h>: POSIX
 * or Windows, chosen by the include path, no #ifdef); this header names them
 * once for the whole tree, as pthread names do.  Code that wants a thread with
 * a callable uses port/thread.h; jobs use the pool (port/task.h).
 *
 * A thread knows the mutexes it holds: a job that fails (common/fail.h) leaves
 * by a jump, from anywhere (a first touch of reserved memory can fail), and
 * where it lands gives back the ones taken since (mutexes_release).  What such
 * a mutex guards may be half changed: the job's own state is thrown away with
 * it, and process-wide state is changed in an order that is right at each step.
 */
#include <array>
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

/* the mutexes this thread holds, in the order taken; one past the array's end
   is not known (nothing nests half as deep) */
struct HeldMutexes {
    int count;
    std::array<Mutex *, 16> mutexes;
};
inline constinit thread_local HeldMutexes held_mutexes = {};

inline void mutex_note_locked(Mutex *m)
{
    HeldMutexes &held = held_mutexes;

    if (held.count < static_cast<int>(held.mutexes.size()))
        held.mutexes[static_cast<size_t>(held.count++)] = m;
}
inline void mutex_note_unlocked(Mutex *m)
{
    HeldMutexes &held = held_mutexes;

    for (int i = held.count; i-- > 0;) {
        if (held.mutexes[static_cast<size_t>(i)] != m)
            continue;
        held.count--;
        for (; i < held.count; i++)
            held.mutexes[static_cast<size_t>(i)] =
                held.mutexes[static_cast<size_t>(i) + 1];
        return;
    }
}

inline void mutex_lock(Mutex *m)
{
    host::mutex_lock(&m->h);
    mutex_note_locked(m);
}
inline bool mutex_trylock(Mutex *m)
{
    if (!host::mutex_trylock(&m->h))
        return false;
    mutex_note_locked(m);
    return true;
}
inline void mutex_unlock(Mutex *m)
{
    mutex_note_unlocked(m);
    host::mutex_unlock(&m->h);
}

/* how many mutexes this thread holds, and those it took since it held `count`
   given back, the last one first */
inline int mutexes_held()
{
    return held_mutexes.count;
}
inline void mutexes_release(int count)
{
    while (held_mutexes.count > count)
        mutex_unlock(
            held_mutexes.mutexes[static_cast<size_t>(held_mutexes.count - 1)]);
}

/* the lock is held to the end of the block; unlock() drops it early
   (the rules of scoped resources: common/scoped-cleanup.h) */
class Lock
{
  public:
    explicit Lock(Mutex &m) : m_(&m)
    {
        mutex_lock(m_);
    }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
    ~Lock()
    {
        unlock();
    }
    void unlock()
    {
        if (m_) {
            mutex_unlock(m_);
            m_ = nullptr;
        }
    }

  private:
    Mutex *m_;
};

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

#define VLOCK_NAME2(a, b) a##b
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): a name made of a line number
#define VLOCK_NAME(a, b) VLOCK_NAME2(a, b)
/* VLOCK(mu): the lock is held to the end of the block (a name is made up) */
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): declares a lock in its caller
#define VLOCK(mu)                                                              \
    port::Lock VLOCK_NAME(vlock_, __LINE__)                                    \
    {                                                                          \
        mu                                                                     \
    }
#endif
