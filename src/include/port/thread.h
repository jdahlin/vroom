#ifndef VCC_PORT_THREAD_H
#define VCC_PORT_THREAD_H
/*
 * port::thread: std::thread's interface over the host's threads (port/sync.h), with no C++ library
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

namespace port
{

namespace detail
{
/* our own placement new: <new> is the C++ library's */
struct Place {
    void *at;
};
} // namespace detail

} // namespace port

inline void *operator new(size_t, port::detail::Place p) noexcept
{
    return p.at;
}
inline void operator delete(void *, port::detail::Place) noexcept
{
}

namespace port
{

class thread
{
  public:
    using native_handle_type = Thread;

    thread() noexcept = default;

    template <class F, class... A>
        requires(!std::is_same_v<std::decay_t<F>, thread>)
    explicit thread(F &&f, A &&...a)
    {
        start([fn = static_cast<F &&>(f),
               ... args = static_cast<A &&>(a)]() mutable {
            fn(static_cast<decltype(args) &&>(args)...);
        });
    }

    thread(thread &&o) noexcept : handle(o.handle), running(o.running)
    {
        o.running = false;
    }
    thread &operator=(thread &&o) noexcept
    {
        if (running)
            VBUG("port::thread misused");
        handle = o.handle;
        running = o.running;
        o.running = false;
        return *this;
    }
    thread(const thread &) = delete;
    thread &operator=(const thread &) = delete;
    ~thread()
    {
        if (running)
            VBUG("port::thread misused");
    }

    bool joinable() const noexcept
    {
        return running;
    }
    native_handle_type native_handle() const noexcept
    {
        return handle;
    }
    void join()
    {
        if (!running)
            VBUG("port::thread misused");
        if (!thread_join(handle))
            VBUG("port::thread join failed");
        running = false;
    }
    void detach()
    {
        if (!running)
            VBUG("port::thread misused");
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
        C *c = static_cast<C *>(p);
        (*c)();
        c->~C();
        free(c);
        return nullptr;
    }
    template <class C> void start(C &&c)
    {
        static_assert(alignof(C) <= alignof(max_align_t),
                      "port::thread: over-aligned capture");
        void *p = malloc(sizeof(C));
        if (!p)
            common::out_of_memory();
        new (detail::Place{p}) C(static_cast<C &&>(c));
        if (!thread_start(&handle, 0, false, run<C>, p))
            common::job_fail("cannot create a thread");
        running = true;
    }

    Thread handle{};
    bool running = false;
};

} // namespace port

#endif
