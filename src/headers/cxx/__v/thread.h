// <mutex>, <shared_mutex>, <condition_variable> and <thread> [thread].
//
// A lock is one word, and a thread that has to wait does it in the kernel (libv++.a).  Nothing of libpthread's is seen.
//
// Not here yet: jthread and stop tokens (C++20).
#pragma once
#include <atomic>
#include <__v/chrono.h>
#include <functional>
#include <__v/shared_ptr.h>
#include <iosfwd>
#include <system_error>

namespace std
{
inline namespace __v1
{

// waits while *p is old, until woken or for ns nanoseconds (-1: for ever); false when the time is up
bool __wait_word(unsigned *__p, unsigned __old, long __ns) noexcept;
void __wake_word(unsigned *__p, bool __all) noexcept;
unsigned long __this_thread() noexcept;

// [thread.mutex.class]: 0 free, 1 locked, 2 locked and somebody may wait
class mutex
{
    unsigned __w = 0;
    void __wait() noexcept;

  public:
    constexpr mutex() noexcept = default;
    mutex(const mutex &) = delete;
    mutex &operator=(const mutex &) = delete;
    void lock()
    {
        if (!try_lock())
            __wait();
    }
    bool try_lock() noexcept
    {
        unsigned __free = 0;
        return __atomic_compare_exchange_n(&__w, &__free, 1, false,
                                           __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }
    void unlock() noexcept
    {
        if (__atomic_exchange_n(&__w, 0, __ATOMIC_RELEASE) == 2)
            __v1::__wake_word(&__w, false);
    }
    bool __try_for(long __ns) noexcept;
};
class timed_mutex : public mutex
{
  public:
    template <class _Rep, class _Period>
    bool try_lock_for(const chrono::duration<_Rep, _Period> &__d)
    {
        return try_lock_until(chrono::steady_clock::now() +
                              chrono::ceil<chrono::nanoseconds>(__d));
    }
    template <class _Clock, class _Dur>
    bool try_lock_until(const chrono::time_point<_Clock, _Dur> &__t)
    {
        for (;;) {
            const long __ns = chrono::__left_until(__t);
            if (this->__try_for(__ns))
                return true;
            if (!__ns)
                return false;
        }
    }
};
// [thread.mutex.recursive]
class recursive_timed_mutex
{
    timed_mutex __m;
    unsigned __n = 0;
    unsigned long __owner = 0;
    bool __own() noexcept
    {
        if (__atomic_load_n(&__owner, __ATOMIC_RELAXED) !=
            __v1::__this_thread())
            return false;
        ++__n;
        return true;
    }
    bool __got(bool __b) noexcept
    {
        if (__b) {
            __atomic_store_n(&__owner, __v1::__this_thread(), __ATOMIC_RELAXED);
            __n = 1;
        }
        return __b;
    }

  public:
    constexpr recursive_timed_mutex() noexcept = default;
    recursive_timed_mutex(const recursive_timed_mutex &) = delete;
    recursive_timed_mutex &operator=(const recursive_timed_mutex &) = delete;
    void lock()
    {
        if (!__own()) {
            __m.lock();
            __got(true);
        }
    }
    bool try_lock() noexcept
    {
        return __own() || __got(__m.try_lock());
    }
    void unlock() noexcept
    {
        if (!--__n) {
            __atomic_store_n(&__owner, 0, __ATOMIC_RELAXED);
            __m.unlock();
        }
    }
    template <class _Rep, class _Period>
    bool try_lock_for(const chrono::duration<_Rep, _Period> &__d)
    {
        return __own() || __got(__m.try_lock_for(__d));
    }
    template <class _Clock, class _Dur>
    bool try_lock_until(const chrono::time_point<_Clock, _Dur> &__t)
    {
        return __own() || __got(__m.try_lock_until(__t));
    }
};
class recursive_mutex
{
    recursive_timed_mutex __m;

  public:
    constexpr recursive_mutex() noexcept = default;
    recursive_mutex(const recursive_mutex &) = delete;
    recursive_mutex &operator=(const recursive_mutex &) = delete;
    void lock()
    {
        __m.lock();
    }
    bool try_lock() noexcept
    {
        return __m.try_lock();
    }
    void unlock() noexcept
    {
        __m.unlock();
    }
};

// [thread.sharedmutex.class]: how many read, and two bits
class shared_mutex
{
    static constexpr unsigned __writer = 1u << 31, __waits = 1u << 30;
    unsigned __w = 0;
    bool __wait(bool __shared, long __ns) noexcept;
    void __wake_all() noexcept;

  public:
    constexpr shared_mutex() noexcept = default;
    shared_mutex(const shared_mutex &) = delete;
    shared_mutex &operator=(const shared_mutex &) = delete;
    void lock()
    {
        if (!try_lock())
            __wait(false, -1);
    }
    bool try_lock() noexcept
    {
        unsigned __free = 0;
        return __atomic_compare_exchange_n(&__w, &__free, __writer, false,
                                           __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }
    void unlock() noexcept
    {
        if (__atomic_exchange_n(&__w, 0, __ATOMIC_RELEASE) & __waits)
            __v1::__wake_word(&__w, true);
    }
    void lock_shared()
    {
        if (!try_lock_shared())
            __wait(true, -1);
    }
    bool try_lock_shared() noexcept
    {
        unsigned __n = __atomic_load_n(&__w, __ATOMIC_RELAXED);
        while (!(__n & (__writer | __waits)))
            if (__atomic_compare_exchange_n(&__w, &__n, __n + 1, true,
                                            __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return true;
        return false;
    }
    void unlock_shared() noexcept
    {
        if (__atomic_sub_fetch(&__w, 1, __ATOMIC_RELEASE) == __waits)
            __wake_all();
    }
    bool __try_for(bool __shared, long __ns) noexcept
    {
        return (__shared ? try_lock_shared() : try_lock()) ||
               (__ns && __wait(__shared, __ns));
    }
};
class shared_timed_mutex : public shared_mutex
{
    template <class _Clock, class _Dur>
    bool __try(bool __shared, const chrono::time_point<_Clock, _Dur> &__t)
    {
        for (;;) {
            const long __ns = chrono::__left_until(__t);
            if (this->__try_for(__shared, __ns))
                return true;
            if (!__ns)
                return false;
        }
    }

  public:
    template <class _Rep, class _Period>
    bool try_lock_for(const chrono::duration<_Rep, _Period> &__d)
    {
        return __try(false, chrono::steady_clock::now() +
                                chrono::ceil<chrono::nanoseconds>(__d));
    }
    template <class _Clock, class _Dur>
    bool try_lock_until(const chrono::time_point<_Clock, _Dur> &__t)
    {
        return __try(false, __t);
    }
    template <class _Rep, class _Period>
    bool try_lock_shared_for(const chrono::duration<_Rep, _Period> &__d)
    {
        return __try(true, chrono::steady_clock::now() +
                               chrono::ceil<chrono::nanoseconds>(__d));
    }
    template <class _Clock, class _Dur>
    bool try_lock_shared_until(const chrono::time_point<_Clock, _Dur> &__t)
    {
        return __try(true, __t);
    }
};

// [thread.lock]
struct defer_lock_t {
    explicit defer_lock_t() = default;
};
struct try_to_lock_t {
    explicit try_to_lock_t() = default;
};
struct adopt_lock_t {
    explicit adopt_lock_t() = default;
};
inline constexpr defer_lock_t defer_lock{};
inline constexpr try_to_lock_t try_to_lock{};
inline constexpr adopt_lock_t adopt_lock{};

template <class _Mx> class [[nodiscard]] lock_guard
{
    _Mx &__m;

  public:
    using mutex_type = _Mx;
    explicit lock_guard(_Mx &__x) : __m(__x)
    {
        __m.lock();
    }
    lock_guard(_Mx &__x, adopt_lock_t) : __m(__x)
    {
    }
    ~lock_guard()
    {
        __m.unlock();
    }
    lock_guard(const lock_guard &) = delete;
    lock_guard &operator=(const lock_guard &) = delete;
};

// unique_lock and shared_lock: the same but for the members of the mutex that they call
#define _VXX_LOCK(__name, __suffix)                                            \
    template <class _Mx> class [[nodiscard]] __name                            \
    {                                                                          \
        _Mx *__m = nullptr;                                                    \
        bool __owns = false;                                                   \
        void __check() const                                                   \
        {                                                                      \
            if (!__m)                                                          \
                __v1::__throw_system_error(EPERM, #__name);                    \
            if (__owns)                                                        \
                __v1::__throw_system_error(EDEADLK, #__name);                  \
        }                                                                      \
                                                                               \
      public:                                                                  \
        using mutex_type = _Mx;                                                \
        __name() noexcept                                                      \
        {                                                                      \
        }                                                                      \
        explicit __name(_Mx &__x) : __m(__builtin_addressof(__x))              \
        {                                                                      \
            __m->lock##__suffix();                                             \
            __owns = true;                                                     \
        }                                                                      \
        __name(_Mx &__x, defer_lock_t) noexcept                                \
            : __m(__builtin_addressof(__x))                                    \
        {                                                                      \
        }                                                                      \
        __name(_Mx &__x, try_to_lock_t)                                        \
            : __m(__builtin_addressof(__x)), __owns(__x.try_lock##__suffix())  \
        {                                                                      \
        }                                                                      \
        __name(_Mx &__x, adopt_lock_t)                                         \
            : __m(__builtin_addressof(__x)), __owns(true)                      \
        {                                                                      \
        }                                                                      \
        template <class _Clock, class _Dur>                                    \
        __name(_Mx &__x, const chrono::time_point<_Clock, _Dur> &__t)          \
            : __m(__builtin_addressof(__x)),                                   \
              __owns(__x.try_lock##__suffix##_until(__t))                      \
        {                                                                      \
        }                                                                      \
        template <class _Rep, class _Period>                                   \
        __name(_Mx &__x, const chrono::duration<_Rep, _Period> &__d)           \
            : __m(__builtin_addressof(__x)),                                   \
              __owns(__x.try_lock##__suffix##_for(__d))                        \
        {                                                                      \
        }                                                                      \
        ~__name()                                                              \
        {                                                                      \
            if (__owns)                                                        \
                __m->unlock##__suffix();                                       \
        }                                                                      \
        __name(__name &&__x) noexcept : __m(__x.__m), __owns(__x.__owns)       \
        {                                                                      \
            __x.__m = nullptr;                                                 \
            __x.__owns = false;                                                \
        }                                                                      \
        __name &operator=(__name &&__x) noexcept                               \
        {                                                                      \
            __name(static_cast<__name &&>(__x)).swap(*this);                   \
            return *this;                                                      \
        }                                                                      \
        void lock()                                                            \
        {                                                                      \
            __check();                                                         \
            __m->lock##__suffix();                                             \
            __owns = true;                                                     \
        }                                                                      \
        bool try_lock()                                                        \
        {                                                                      \
            __check();                                                         \
            return __owns = __m->try_lock##__suffix();                         \
        }                                                                      \
        template <class _Rep, class _Period>                                   \
        bool try_lock_for(const chrono::duration<_Rep, _Period> &__d)          \
        {                                                                      \
            __check();                                                         \
            return __owns = __m->try_lock##__suffix##_for(__d);                \
        }                                                                      \
        template <class _Clock, class _Dur>                                    \
        bool try_lock_until(const chrono::time_point<_Clock, _Dur> &__t)       \
        {                                                                      \
            __check();                                                         \
            return __owns = __m->try_lock##__suffix##_until(__t);              \
        }                                                                      \
        void unlock()                                                          \
        {                                                                      \
            if (!__owns)                                                       \
                __v1::__throw_system_error(EPERM, #__name);                    \
            __m->unlock##__suffix();                                           \
            __owns = false;                                                    \
        }                                                                      \
        void swap(__name &__x) noexcept                                        \
        {                                                                      \
            __v1::swap(__m, __x.__m);                                          \
            __v1::swap(__owns, __x.__owns);                                    \
        }                                                                      \
        friend void swap(__name &__x, __name &__y) noexcept                    \
        {                                                                      \
            __x.swap(__y);                                                     \
        }                                                                      \
        _Mx *release() noexcept                                                \
        {                                                                      \
            _Mx *__x = __m;                                                    \
            __m = nullptr;                                                     \
            __owns = false;                                                    \
            return __x;                                                        \
        }                                                                      \
        bool owns_lock() const noexcept                                        \
        {                                                                      \
            return __owns;                                                     \
        }                                                                      \
        explicit operator bool() const noexcept                                \
        {                                                                      \
            return __owns;                                                     \
        }                                                                      \
        _Mx *mutex() const noexcept                                            \
        {                                                                      \
            return __m;                                                        \
        }                                                                      \
    };
_VXX_LOCK(unique_lock, )
_VXX_LOCK(shared_lock, _shared)
#undef _VXX_LOCK

// [thread.lock.algorithm]
template <class _L1, class... _Ln> int try_lock(_L1 &__first, _Ln &...__rest)
{
    unique_lock<_L1> __l(__first, try_to_lock);
    if (!__l)
        return 0;
    if constexpr (sizeof...(_Ln) == 1) {
        if (!(__rest.try_lock() && ...))
            return 1;
    } else if constexpr (sizeof...(_Ln) != 0) {
        const int __i = __v1::try_lock(__rest...);
        if (__i != -1)
            return __i + 1;
    }
    __l.release();
    return -1;
}
// (waits for the lock __i, which was taken, and tries the others: no order is
// needed.  Returns the one that is taken now, or -1)
template <size_t __turned, class _L1, class... _Ln>
int __lock_from(int __i, _L1 &__first, _Ln &...__rest)
{
    int __busy;
    if constexpr (__turned != sizeof...(_Ln)) {
        if (__i != 0) {
            __busy =
                __v1::__lock_from<__turned + 1>(__i - 1, __rest..., __first);
            return __busy == -1
                       ? -1
                       : (__busy + 1) % static_cast<int>(sizeof...(_Ln) + 1);
        }
    }
    unique_lock<_L1> __l(__first);
    __busy = __v1::try_lock(__rest...);
    if (__busy == -1)
        __l.release();
    return __busy == -1 ? -1
                        : (__busy + 1) % static_cast<int>(sizeof...(_Ln) + 1);
}
template <class _L1, class _L2, class... _Ln>
void lock(_L1 &__x, _L2 &__y, _Ln &...__rest)
{
    for (int __i = 0; __i != -1;)
        __i = __v1::__lock_from<0>(__i, __x, __y, __rest...);
}
template <class... _Mx> class [[nodiscard]] scoped_lock
{
    tuple<_Mx &...> __m;

  public:
    explicit scoped_lock(_Mx &...__x) : __m(__x...)
    {
        __v1::lock(__x...);
    }
    explicit scoped_lock(adopt_lock_t, _Mx &...__x) : __m(__x...)
    {
    }
    ~scoped_lock()
    {
        __v1::apply([](_Mx &...__x) { (__x.unlock(), ...); }, __m);
    }
    scoped_lock(const scoped_lock &) = delete;
    scoped_lock &operator=(const scoped_lock &) = delete;
};
template <class _Mx> class [[nodiscard]] scoped_lock<_Mx>
{
    _Mx &__m;

  public:
    using mutex_type = _Mx;
    explicit scoped_lock(_Mx &__x) : __m(__x)
    {
        __m.lock();
    }
    explicit scoped_lock(adopt_lock_t, _Mx &__x) : __m(__x)
    {
    }
    ~scoped_lock()
    {
        __m.unlock();
    }
    scoped_lock(const scoped_lock &) = delete;
    scoped_lock &operator=(const scoped_lock &) = delete;
};
template <> class [[nodiscard]] scoped_lock<>
{
  public:
    explicit scoped_lock()
    {
    }
    explicit scoped_lock(adopt_lock_t)
    {
    }
    scoped_lock(const scoped_lock &) = delete;
    scoped_lock &operator=(const scoped_lock &) = delete;
};

// [thread.once]: 0 not yet, 1 in a call, 2 in a call and somebody waits, 3 done
class once_flag
{
    unsigned __w = 0;
    template <class _Fn, class... _Args>
    friend void call_once(once_flag &, _Fn &&, _Args &&...);
    bool __begin() noexcept; // false when it is done
    void __end(bool __done) noexcept;

  public:
    constexpr once_flag() noexcept = default;
    once_flag(const once_flag &) = delete;
    once_flag &operator=(const once_flag &) = delete;
};
template <class _Fn, class... _Args>
void call_once(once_flag &__f, _Fn &&__fn, _Args &&...__args)
{
    if (__atomic_load_n(&__f.__w, __ATOMIC_ACQUIRE) == 3 || !__f.__begin())
        return;
    struct __guard {
        once_flag &__f;
        bool __done = false;
        ~__guard()
        {
            __f.__end(__done);
        }
    } __g{__f};
    __builtin_invoke(static_cast<_Fn &&>(__fn),
                     static_cast<_Args &&>(__args)...);
    __g.__done = true;
}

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
    shared_ptr<mutex> __m;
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
    condition_variable_any() : __m(__v1::make_shared<mutex>())
    {
    }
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
        const shared_ptr<mutex> __k = __m;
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
        const shared_ptr<mutex> __k = __m;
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
};

// [thread.thread.class]
struct __thread_start {
    void (*__run)(__thread_start *); // ends the object too
};
template <class _Seq, class... _Tp> struct __thread_call;
template <size_t... __i, class... _Tp>
struct __thread_call<integer_sequence<size_t, __i...>, _Tp...>
    : __thread_start {
    tuple<_Tp...> __t;
    template <class... _Args>
    explicit __thread_call(int, _Args &&...__args)
        : __thread_start{&__call}, __t(static_cast<_Args &&>(__args)...)
    {
    }
    static void __call(__thread_start *__s)
    {
        unique_ptr<__thread_call> __p(static_cast<__thread_call *>(__s));
        __builtin_invoke(static_cast<_Tp &&>(__v1::get<__i>(__p->__t))...);
    }
};
class thread
{
  public:
    using native_handle_type = unsigned long; // pthread_t
    class id
    {
        unsigned long __t = 0;
        friend class thread;

      public:
        constexpr id() noexcept = default;
        explicit constexpr id(unsigned long __x) noexcept : __t(__x)
        {
        }
        constexpr unsigned long __number() const noexcept
        {
            return __t;
        }
        friend bool operator==(id __x, id __y) noexcept
        {
            return __x.__t == __y.__t;
        }
#if __cplusplus >= 202002L
        friend strong_ordering operator<=>(id __x, id __y) noexcept
        {
            return __x.__t <=> __y.__t;
        }
#else
        friend bool operator!=(id __x, id __y) noexcept
        {
            return __x.__t != __y.__t;
        }
        friend bool operator<(id __x, id __y) noexcept
        {
            return __x.__t < __y.__t;
        }
        friend bool operator>(id __x, id __y) noexcept
        {
            return __x.__t > __y.__t;
        }
        friend bool operator<=(id __x, id __y) noexcept
        {
            return __x.__t <= __y.__t;
        }
        friend bool operator>=(id __x, id __y) noexcept
        {
            return __x.__t >= __y.__t;
        }
#endif
    };

  private:
    id __t;
    void __start(__thread_start *);

  public:
    thread() noexcept = default;
    template <class _Fn, class... _Args,
              enable_if_t<!__is_same(__remove_cvref(_Fn), thread), int> = 0>
    explicit thread(_Fn &&__fn, _Args &&...__args)
    {
        static_assert(is_invocable_v<__decay(_Fn), __decay(_Args)...>,
                      "the arguments are what the function takes "
                      "[thread.thread.constr]/4");
        using _Call = __thread_call<make_index_sequence<sizeof...(_Args) + 1>,
                                    __decay(_Fn), __decay(_Args)...>;
        unique_ptr<_Call> __c(new _Call(0, static_cast<_Fn &&>(__fn),
                                        static_cast<_Args &&>(__args)...));
        __start(__c.get());
        __c.release();
    }
    ~thread()
    {
        if (joinable())
            std::terminate();
    }
    thread(const thread &) = delete;
    thread(thread &&__x) noexcept : __t(__x.__t)
    {
        __x.__t = id();
    }
    thread &operator=(const thread &) = delete;
    thread &operator=(thread &&__x) noexcept
    {
        if (joinable())
            std::terminate();
        __t = __x.__t;
        __x.__t = id();
        return *this;
    }
    void swap(thread &__x) noexcept
    {
        const id __old = __t;
        __t = __x.__t;
        __x.__t = __old;
    }
    friend void swap(thread &__x, thread &__y) noexcept
    {
        __x.swap(__y);
    }
    bool joinable() const noexcept
    {
        return __t.__t;
    }
    void join();
    void detach();
    id get_id() const noexcept
    {
        return __t;
    }
    native_handle_type native_handle() noexcept
    {
        return __t.__t;
    }
    static unsigned hardware_concurrency() noexcept;
};
template <> struct hash<thread::id> {
    size_t operator()(thread::id __t) const noexcept
    {
        return __t.__number();
    }
};
template <class _Ch, class _Tr>
basic_ostream<_Ch, _Tr> &operator<<(basic_ostream<_Ch, _Tr> &__o,
                                    thread::id __t)
{
    return __o << __t.__number();
}
namespace this_thread
{
inline thread::id get_id() noexcept
{
    return thread::id(__v1::__this_thread());
}
void yield() noexcept;
void __sleep(long __ns) noexcept;
template <class _Rep, class _Period>
void sleep_for(const chrono::duration<_Rep, _Period> &__d)
{
    if (__d > __d.zero())
        this_thread::__sleep(chrono::ceil<chrono::nanoseconds>(__d).count());
}
template <class _Clock, class _Dur>
void sleep_until(const chrono::time_point<_Clock, _Dur> &__t)
{
    while (const long __ns = chrono::__left_until(__t))
        this_thread::__sleep(__ns);
}
} // namespace this_thread

} // namespace __v1
} // namespace std
