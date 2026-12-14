#ifndef VCC_PORT_THREAD_H
#define VCC_PORT_THREAD_H
/*
 * port::OwnedThread: std::thread's interface over the host's threads (port/sync.h), with no C++ library
 * (vcc is built with -nostdinc++ and links none).  As std::thread: the
 * callable and its arguments are moved or copied into the new thread; a
 * joinable thread that is destroyed or assigned to aborts.  Not provided:
 * pointers to members as the callable, get_id.  Without exceptions, a
 * thread that cannot be started aborts.
 *
 * Compile jobs belong on the pool (port/task.h), which keeps them inside
 * the CPU budget; this is for threads with their own life.
 */
#include <type_traits>
#include <stddef.h>
#include <stdlib.h>
#include "common/fail.h"
#include "port/sync.h"

namespace port::detail
{
/* our own placement new: <new> is the C++ library's.  A class's operator new, so that none is declared at global
   scope: the thread's callable is put into malloc'ed memory as a Boxed */
struct Place {
    void *at;
};
template <class C> struct Boxed {
    C callable;
    static void *operator new(size_t, Place p) noexcept
    {
        return p.at;
    }
    static void operator delete(void *, Place) noexcept
    {
    }
};
} // namespace port::detail

namespace port
{

class OwnedThread
{
  public:
    using NativeHandle = Thread;

    OwnedThread() noexcept = default;

    template <class F, class... A>
        requires(!std::is_same_v<std::decay_t<F>, OwnedThread>)
    explicit OwnedThread(F &&f, A &&...a)
    {
        start([fn = static_cast<F &&>(f),
               ... args = static_cast<A &&>(a)]() mutable {
            fn(static_cast<decltype(args) &&>(args)...);
        });
    }

    OwnedThread(OwnedThread &&o) noexcept : handle(o.handle), running(o.running)
    {
        o.running = false;
    }
    OwnedThread &operator=(OwnedThread &&o) noexcept
    {
        if (running)
            VBUG("port::OwnedThread misused");
        handle = o.handle;
        running = o.running;
        o.running = false;
        return *this;
    }
    OwnedThread(const OwnedThread &) = delete;
    OwnedThread &operator=(const OwnedThread &) = delete;
    ~OwnedThread()
    {
        if (running)
            VBUG("port::OwnedThread misused");
    }

    bool joinable() const noexcept
    {
        return running;
    }
    NativeHandle native_handle() const noexcept
    {
        return handle;
    }
    void join()
    {
        if (!running)
            VBUG("port::OwnedThread misused");
        if (!thread_join(handle))
            VBUG("port::OwnedThread join failed");
        running = false;
    }
    void detach()
    {
        if (!running)
            VBUG("port::OwnedThread misused");
        thread_detach(handle);
        running = false;
    }
    static unsigned hardware_concurrency() noexcept
    {
        return online_cpus();
    }

  private:
    template <class C> static void *run(void *p)
    {
        auto *box = static_cast<detail::Boxed<C> *>(p);
        box->callable();
        box->~Boxed();
        free(box);
        return nullptr;
    }
    template <class C> void start(C &&c)
    {
        static_assert(alignof(C) <= alignof(max_align_t),
                      "port::OwnedThread: over-aligned capture");
        void *p = malloc(sizeof(detail::Boxed<C>));
        if (!p)
            common::out_of_memory();
        new (detail::Place{p}) detail::Boxed<C>{static_cast<C &&>(c)};
        if (!thread_start(&handle, 0, false, run<C>, p))
            common::job_fail("cannot create a thread");
        running = true;
    }

    Thread handle{};
    bool running = false;
};

} // namespace port

#endif
