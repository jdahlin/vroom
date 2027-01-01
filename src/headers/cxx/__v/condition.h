// <condition_variable> [thread.condition].
#pragma once
#include <__v/mutex.h>
#include <new>
#if __cplusplus >= 202002L
#include <__v/stop_token.h>
#endif

namespace std
{
inline namespace __v1
{

// [thread.condition]
enum class cv_status { no_timeout, timeout };
class condition_variable
{
    struct __waiter;
    __waiter *__first = nullptr; // who waits, in the order they came
    __waiter *__last = nullptr;
    void __add(__waiter &) noexcept;
    void __remove(__waiter &) noexcept;
    bool __wait(mutex &, long __ns) noexcept;

  public:
    constexpr condition_variable() noexcept = default;
    condition_variable(const condition_variable &) = delete;
    condition_variable &operator=(const condition_variable &) = delete;
    void notify_one() noexcept;
    void notify_all() noexcept;
    void wait(unique_lock<mutex> &__l) noexcept
    {
        __wait(*__l.mutex(), -1);
    }
    template <class _Pred> void wait(unique_lock<mutex> &__l, _Pred __pred)
    {
        while (!__pred())
            wait(__l);
    }
    template <class _Clock, class _Dur>
    cv_status wait_until(unique_lock<mutex> &__l,
                         const chrono::time_point<_Clock, _Dur> &__t)
    {
        if (__wait(*__l.mutex(), chrono::__left_until(__t)) ||
            _Clock::now() < __t)
            return cv_status::no_timeout;
        return cv_status::timeout;
    }
    template <class _Clock, class _Dur, class _Pred>
    bool wait_until(unique_lock<mutex> &__l,
                    const chrono::time_point<_Clock, _Dur> &__t, _Pred __pred)
    {
        while (!__pred())
            if (wait_until(__l, __t) == cv_status::timeout)
                return __pred();
        return true;
    }
    template <class _Rep, class _Period>
    cv_status wait_for(unique_lock<mutex> &__l,
                       const chrono::duration<_Rep, _Period> &__d)
    {
        return wait_until(__l, chrono::steady_clock::now() +
                                   chrono::ceil<chrono::nanoseconds>(__d));
    }
    template <class _Rep, class _Period, class _Pred>
    bool wait_for(unique_lock<mutex> &__l,
                  const chrono::duration<_Rep, _Period> &__d, _Pred __pred)
    {
        return wait_until(__l,
                          chrono::steady_clock::now() +
                              chrono::ceil<chrono::nanoseconds>(__d),
                          static_cast<_Pred &&>(__pred));
    }
};
// [thread.condition.nonmember]
void notify_all_at_thread_exit(condition_variable &, unique_lock<mutex>);
class condition_variable_any
{
    condition_variable __c;
    // (who waits keeps it: the object may end once all are notified)
    class __shared_lock
    {
        struct __counted {
            mutex __m;
            unsigned __n = 1;
        } *__p;

      public:
        __shared_lock() : __p(new __counted)
        {
        }
        __shared_lock(const __shared_lock &__x) noexcept : __p(__x.__p)
        {
            __atomic_fetch_add(&__p->__n, 1, __ATOMIC_RELAXED);
        }
        __shared_lock &operator=(const __shared_lock &) = delete;
        ~__shared_lock()
        {
            if (__atomic_sub_fetch(&__p->__n, 1, __ATOMIC_ACQ_REL) == 0)
                delete __p;
        }
        mutex &operator*() const noexcept
        {
            return __p->__m;
        }
    } __m;
    // unlocks l while it waits, and locks it again when the inner lock is gone
    template <class _Lock> struct __outside {
        _Lock &__l;
        explicit __outside(_Lock &__x) : __l(__x)
        {
            __l.unlock();
        }
        ~__outside()
        {
            __l.lock();
        }
    };

  public:
    condition_variable_any() = default;
    condition_variable_any(const condition_variable_any &) = delete;
    condition_variable_any &operator=(const condition_variable_any &) = delete;
    void notify_one() noexcept
    {
        lock_guard<mutex> __g(*__m);
        __c.notify_one();
    }
    void notify_all() noexcept
    {
        lock_guard<mutex> __g(*__m);
        __c.notify_all();
    }
    template <class _Lock> void wait(_Lock &__l)
    {
        const __shared_lock __k = __m;
        unique_lock<mutex> __i(*__k);
        __outside<_Lock> __o(__l);
        unique_lock<mutex> __j(static_cast<unique_lock<mutex> &&>(__i));
        __c.wait(__j);
    }
    template <class _Lock, class _Pred> void wait(_Lock &__l, _Pred __pred)
    {
        while (!__pred())
            wait(__l);
    }
    template <class _Lock, class _Clock, class _Dur>
    cv_status wait_until(_Lock &__l,
                         const chrono::time_point<_Clock, _Dur> &__t)
    {
        const __shared_lock __k = __m;
        unique_lock<mutex> __i(*__k);
        __outside<_Lock> __o(__l);
        unique_lock<mutex> __j(static_cast<unique_lock<mutex> &&>(__i));
        return __c.wait_until(__j, __t);
    }
    template <class _Lock, class _Clock, class _Dur, class _Pred>
    bool wait_until(_Lock &__l, const chrono::time_point<_Clock, _Dur> &__t,
                    _Pred __pred)
    {
        while (!__pred())
            if (wait_until(__l, __t) == cv_status::timeout)
                return __pred();
        return true;
    }
    template <class _Lock, class _Rep, class _Period>
    cv_status wait_for(_Lock &__l, const chrono::duration<_Rep, _Period> &__d)
    {
        return wait_until(__l, chrono::steady_clock::now() +
                                   chrono::ceil<chrono::nanoseconds>(__d));
    }
    template <class _Lock, class _Rep, class _Period, class _Pred>
    bool wait_for(_Lock &__l, const chrono::duration<_Rep, _Period> &__d,
                  _Pred __pred)
    {
        return wait_until(__l,
                          chrono::steady_clock::now() +
                              chrono::ceil<chrono::nanoseconds>(__d),
                          static_cast<_Pred &&>(__pred));
    }

#if __cplusplus >= 202002L
    // [thread.condvarany.intwait]: false when it was asked to stop, or was late, and the condition does not hold
  private:
    struct __wakes {
        condition_variable_any &__c;
        void operator()() const noexcept
        {
            __c.notify_all();
        }
    };
    // waits once; false when it is asked to stop.  Who asks has to have the inner lock, so that it is seen here or wakes
    template <class _Lock, class _Wait>
    bool __wait_or_stop(_Lock &__l, const stop_token &__s, _Wait __wait)
    {
        const __shared_lock __k = __m;
        unique_lock<mutex> __i(*__k);
        if (__s.stop_requested())
            return false;
        __outside<_Lock> __o(__l);
        unique_lock<mutex> __j(static_cast<unique_lock<mutex> &&>(__i));
        __wait(__j);
        return true;
    }

  public:
    template <class _Lock, class _Pred>
    bool wait(_Lock &__l, stop_token __s, _Pred __pred)
    {
        if (__s.stop_requested())
            return __pred();
        const stop_callback<__wakes> __b(__s, __wakes{*this});
        while (!__pred())
            if (!__wait_or_stop(
                    __l, __s, [&](unique_lock<mutex> &__j) { __c.wait(__j); }))
                return __pred();
        return true;
    }
    template <class _Lock, class _Clock, class _Dur, class _Pred>
    bool wait_until(_Lock &__l, stop_token __s,
                    const chrono::time_point<_Clock, _Dur> &__t, _Pred __pred)
    {
        if (__s.stop_requested())
            return __pred();
        const stop_callback<__wakes> __b(__s, __wakes{*this});
        while (!__pred()) {
            cv_status __how = cv_status::no_timeout;
            if (!__wait_or_stop(__l, __s,
                                [&](unique_lock<mutex> &__j) {
                                    __how = __c.wait_until(__j, __t);
                                }) ||
                __how == cv_status::timeout)
                return __pred();
        }
        return true;
    }
    template <class _Lock, class _Rep, class _Period, class _Pred>
    bool wait_for(_Lock &__l, stop_token __s,
                  const chrono::duration<_Rep, _Period> &__d, _Pred __pred)
    {
        return wait_until(__l, static_cast<stop_token &&>(__s),
                          chrono::steady_clock::now() +
                              chrono::ceil<chrono::nanoseconds>(__d),
                          static_cast<_Pred &&>(__pred));
    }
#endif
};

} // namespace __v1
} // namespace std
