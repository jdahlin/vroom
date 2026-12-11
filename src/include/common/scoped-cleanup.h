/*
 * Scoped resources: a variable that gives its resource back on every exit
 * from its block (return, break, goto), so the error paths of the tools do
 * not have to repeat the frees.
 *
 *   common::AutoFree p = malloc_typed;   free(p) at the end of the block
 *   common::AutoFree<bool> seen = nullptr;  (the type when there is no pointer to deduce it from)
 *   common::AutoFd fd = open(...);       close(fd) unless fd < 0; fd.close() now
 *   port::MappedFile m;                  unmapped at the end (port/file.h)
 *   common::Lock g{mu};                  unlocked at the end; g.unlock() drops it early
 *   common::ScopeExit done{[&] { ... }}; runs the lambda at the end
 *
 * The variables are the resource: they convert to the pointer or the
 * descriptor, and assigning one replaces it without giving the old back (a
 * realloc'ed pointer is assigned, not freed first).
 *
 * Rules:
 *   - A destructor runs when the block is left normally; longjmp and exit()
 *     skip it.  Leave a lock before a longjmp (emit's efatal does) and use
 *     these only where nothing jumps out of the scope.
 *   - A scope that holds one of these must not call anything that can
 *     vjob_fail (common/fail.h: it leaves through a longjmp, or exits, and
 *     the destructor never runs): allocation helpers, a vbuffer without
 *     VBUFFER_STICKY, the regions, the text buffer.  Inside such a scope use
 *     what fails by a flag or a result (a VBUFFER_STICKY vbuffer: check
 *     `failed`; plain malloc and a check), or take the resource out
 *     (`release()`) before the call.
 *   - To hand the resource over, release() it: it returns the pointer or
 *     the descriptor and leaves nullptr or -1 behind.
 */
#ifndef VCC_COMMON_SCOPED_CLEANUP_H
#define VCC_COMMON_SCOPED_CLEANUP_H

#include <stdlib.h>
#include "port/fd.h"
#include "port/sync.h"

namespace common
{

template <class T> class AutoFree
{
  public:
    AutoFree(T *p) : p_(p)
    {
    }
    AutoFree(const AutoFree &) = delete;
    AutoFree &operator=(const AutoFree &) = delete;
    ~AutoFree()
    {
        free(p_);
    }
    AutoFree &operator=(T *p)
    {
        p_ = p;
        return *this;
    }
    operator T *() const
    {
        return p_;
    }
    T *operator->() const
    {
        return p_;
    }
    T *get() const
    {
        return p_;
    }
    T *release()
    {
        T *p = p_;
        p_ = nullptr;
        return p;
    }

  private:
    T *p_;
};
template <class T> AutoFree(T *) -> AutoFree<T>;

class AutoFd
{
  public:
    AutoFd(int fd) : fd_(fd)
    {
    }
    AutoFd(const AutoFd &) = delete;
    AutoFd &operator=(const AutoFd &) = delete;
    ~AutoFd()
    {
        close();
    }
    AutoFd &operator=(int fd)
    {
        fd_ = fd;
        return *this;
    }
    operator int() const
    {
        return fd_;
    }
    /* close now, early: the destructor then finds -1 */
    void close()
    {
        if (fd_ >= 0)
            port::file_close(fd_);
        fd_ = -1;
    }
    int release()
    {
        int fd = fd_;
        fd_ = -1;
        return fd;
    }

  private:
    int fd_;
};

class Lock
{
  public:
    explicit Lock(port::Mutex &m) : m_(&m)
    {
        port::mutex_lock(m_);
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
            port::mutex_unlock(m_);
            m_ = nullptr;
        }
    }

  private:
    port::Mutex *m_;
};

template <class F> class ScopeExit
{
  public:
    explicit ScopeExit(F f) : f_(static_cast<F &&>(f))
    {
    }
    ScopeExit(const ScopeExit &) = delete;
    ScopeExit &operator=(const ScopeExit &) = delete;
    ~ScopeExit()
    {
        f_();
    }

  private:
    F f_;
};

} // namespace common

#define VDEFER_CAT2(a, b) a##b
#define VDEFER_CAT(a, b) VDEFER_CAT2(a, b)
/* VLOCK(mu): the lock is held to the end of the block (a name is made up) */
#define VLOCK(mu)                                                              \
    common::Lock VDEFER_CAT(vlock_, __LINE__)                                  \
    {                                                                          \
        mu                                                                     \
    }
#endif
