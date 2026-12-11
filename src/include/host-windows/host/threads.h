#ifndef VCC_HOST_THREADS_H
#define VCC_HOST_THREADS_H
/*
 * The host's threads and locks, Windows: port/sync.h is the interface, this is
 * one of its two implementations (include/host-posix/host/threads.h is the other).
 * Slim reader/writer locks, condition variables and one-time initialization
 * from kernel32: no more than pthread's mutexes and condition variables cost.
 */
#include <stddef.h>
#include <windows.h>

namespace port::host
{

using Mutex = SRWLOCK;
using Cond = CONDITION_VARIABLE;
using Once = INIT_ONCE;
using Thread = HANDLE;

#define HOST_MUTEX_INIT SRWLOCK_INIT
#define HOST_COND_INIT CONDITION_VARIABLE_INIT
#define HOST_ONCE_INIT INIT_ONCE_STATIC_INIT

inline void mutex_init(Mutex *m)
{
    InitializeSRWLock(m);
}
inline void mutex_destroy(Mutex *)
{
}
inline void mutex_lock(Mutex *m)
{
    AcquireSRWLockExclusive(m);
}
inline bool mutex_trylock(Mutex *m)
{
    return TryAcquireSRWLockExclusive(m) != 0;
}
inline void mutex_unlock(Mutex *m)
{
    ReleaseSRWLockExclusive(m);
}

inline void cond_init(Cond *c)
{
    InitializeConditionVariable(c);
}
inline void cond_destroy(Cond *)
{
}
inline void cond_signal(Cond *c)
{
    WakeConditionVariable(c);
}
inline void cond_broadcast(Cond *c)
{
    WakeAllConditionVariable(c);
}
inline void cond_wait(Cond *c, Mutex *m)
{
    SleepConditionVariableSRW(c, m, INFINITE, 0);
}

/* InitOnceExecuteOnce passes the routine through its context pointer */
inline BOOL CALLBACK once_thunk(PINIT_ONCE, PVOID fn, PVOID *)
{
    reinterpret_cast<void (*)()>(
        fn)(); // cast: a function pointer as the context
    return TRUE;
}
inline void once(Once *o, void (*fn)())
{
    InitOnceExecuteOnce(o, once_thunk, reinterpret_cast<PVOID>(fn), nullptr);
}

struct ThreadStart {
    void *(*fn)(void *);
    void *arg;
};
inline DWORD WINAPI thread_thunk(LPVOID p)
{
    ThreadStart s = *static_cast<ThreadStart *>(p);
    HeapFree(GetProcessHeap(), 0, p);
    s.fn(s.arg);
    return 0;
}
inline bool thread_start(Thread *t, size_t stack_size, bool detached,
                         void *(*fn)(void *), void *arg)
{
    auto *s = static_cast<ThreadStart *>(
        HeapAlloc(GetProcessHeap(), 0, sizeof(ThreadStart)));
    if (!s)
        return false;
    *s = {fn, arg};
    HANDLE h = CreateThread(nullptr, stack_size, thread_thunk, s,
                            STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!h) {
        HeapFree(GetProcessHeap(), 0, s);
        return false;
    }
    if (detached) {
        CloseHandle(h);
        h = nullptr;
    }
    *t = h;
    return true;
}
inline void thread_prefer_interactive()
{
}
inline void thread_yield()
{
    SwitchToThread();
}
inline bool thread_join(Thread t)
{
    bool done = WaitForSingleObject(t, INFINITE) == WAIT_OBJECT_0;
    CloseHandle(t);
    return done;
}
inline void thread_detach(Thread t)
{
    CloseHandle(t);
}
inline unsigned online_cpus()
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwNumberOfProcessors;
}

} // namespace port::host
#endif
