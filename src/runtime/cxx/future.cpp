// <future>'s shared state, and what happens when a thread ends.
#include <future>
#include <pthread.h>

namespace std
{
inline namespace __v1
{

// What a thread does when it ends: after the destructors of its thread_local objects, since the system ends the values
// of keys behind them ([futures.state]/10, [thread.condition.nonmember]/2).
struct __at_thread_exit {
    __at_thread_exit *next;
    __future_state *state;
    bool owns;
    condition_variable *changed;
    mutex *held;

    static void run(void *first)
    {
        auto *a = static_cast<__at_thread_exit *>(first);
        while (a) {
            if (a->state) {
                a->state->__publish();
                if (a->owns)
                    a->state->__release();
            }
            if (a->changed) {
                a->held->unlock();
                a->changed->notify_all();
            }
            __at_thread_exit *const next = a->next;
            delete a;
            a = next;
        }
    }
    static pthread_key_t key()
    {
        static const pthread_key_t made = [] {
            pthread_key_t k;
            if (const int e = pthread_key_create(&k, run))
                __throw_system_error(e, "a key for the end of a thread");
            return k;
        }();
        return made;
    }
    static __at_thread_exit *last()
    {
        return static_cast<__at_thread_exit *>(pthread_getspecific(key()));
    }
    // one that does nothing yet
    static __at_thread_exit *add()
    {
        auto *a =
            new __at_thread_exit{last(), nullptr, false, nullptr, nullptr};
        if (const int e = pthread_setspecific(key(), a)) {
            delete a;
            __throw_system_error(e, "the end of a thread");
        }
        return a;
    }
};

void notify_all_at_thread_exit(condition_variable &c, unique_lock<mutex> l)
{
    __at_thread_exit *const a = __at_thread_exit::add();
    a->changed = &c;
    a->held = l.release();
}

// ---- errors ----

namespace
{
class errors_of_futures : public error_category
{
  public:
    const char *name() const noexcept override
    {
        return "future";
    }
    string message(int v) const override
    {
        switch (static_cast<future_errc>(v)) {
        case future_errc::broken_promise:
            return "the promise ended without a result";
        case future_errc::future_already_retrieved:
            return "the future was already taken";
        case future_errc::promise_already_satisfied:
            return "the promise has a result already";
        case future_errc::no_state:
            return "no shared state";
        }
        return "unknown error of a future";
    }
};
// never ended: an object that ends after it can still ask
union Forever {
    errors_of_futures value;
    constexpr Forever() : value()
    {
    }
    ~Forever()
    {
    }
};
constinit Forever category;
} // namespace

const error_category &future_category() noexcept
{
    return category.value;
}
future_error::future_error(future_errc e)
    : logic_error(make_error_code(e).message()), __c(make_error_code(e))
{
}
future_error::~future_error() noexcept = default;
void __throw_future_error(future_errc e)
{
    throw future_error(e);
}

// ---- [futures.state] ----

__future_state::~__future_state() = default;
void __future_state::__run()
{
}
void __future_state::__release() noexcept
{
    if (__atomic_fetch_sub(&__owners, 1, __ATOMIC_ACQ_REL) == 1)
        __end();
}
void __future_state::__take()
{
    lock_guard<mutex> l(__m);
    if (__taken)
        __throw_future_error(future_errc::future_already_retrieved);
    __taken = true;
}
void __future_state::__publish() noexcept
{
    if (__atomic_exchange_n(&__ready, 1, __ATOMIC_ACQ_REL) == 2)
        __wake_word(&__ready, true);
}
void __future_state::__begin(bool at_exit)
{
    if (at_exit)
        __at_thread_exit::add();
    __m.lock();
    if (!__has)
        return;
    __m.unlock();
    __throw_future_error(future_errc::promise_already_satisfied);
}
void __future_state::__give_up() noexcept
{
    __m.unlock();
}
void __future_state::__finish(bool at_exit) noexcept
{
    __has = true;
    if (!at_exit) {
        __publish();
        __m.unlock();
        return;
    }
    __at_thread_exit *const a = __at_thread_exit::last();
    a->state = this;
    // (who owns the state of an async waits for its thread)
    a->owns = !__in_thread;
    if (a->owns)
        __share();
    __m.unlock();
}
void __future_state::__fail(exception_ptr e, bool at_exit)
{
    __begin(at_exit);
    __e = static_cast<exception_ptr &&>(e);
    __finish(at_exit);
}
void __future_state::__abandon() noexcept
{
    if (__is_only_owner())
        return;
    lock_guard<mutex> l(__m);
    if (__has)
        return;
    __e = make_exception_ptr(future_error(future_errc::broken_promise));
    __has = true;
    __publish();
}
future_status __future_state::__wait_for(long ns)
{
    {
        lock_guard<mutex> l(__m);
        if (__deferred)
            return future_status::deferred;
    }
    for (;;) {
        unsigned was = __atomic_load_n(&__ready, __ATOMIC_ACQUIRE);
        if (was == 1)
            return future_status::ready;
        if (!was &&
            !__atomic_compare_exchange_n(&__ready, &was, 2, false,
                                         __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE))
            continue;
        const bool in_time = __wait_word(&__ready, 2, ns);
        if (__atomic_load_n(&__ready, __ATOMIC_ACQUIRE) == 1)
            return future_status::ready;
        // (a wait for some time begins again at the caller, who knows the time)
        if (ns >= 0 || !in_time)
            return future_status::timeout;
    }
}
void __future_state::__wait()
{
    __m.lock();
    const bool mine = __deferred;
    __deferred = false;
    __m.unlock();
    if (mine)
        __run();
    while (__wait_for(-1) != future_status::ready) {
    }
}
void __future_state::__wait_result()
{
    __wait();
    if (__e)
        rethrow_exception(__e);
}
void __future_state::__start(thread &t, launch how)
{
    if ((how & launch::async) == launch::async) {
        __in_thread = true;
        try {
            thread made([](__future_state *s) { s->__run(); }, this);
            t.swap(made);
            return;
        } catch (const system_error &) {
            if ((how & launch::deferred) != launch::deferred)
                throw;
            __in_thread = false;
        }
    }
    __deferred = true;
}

} // namespace __v1
} // namespace std
