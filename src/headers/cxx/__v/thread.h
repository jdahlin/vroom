// <thread> [thread.threads].
#pragma once
#include <__v/chrono.h>
#include <exception>
#include <iosfwd>
#include <new>
#include <tuple>
#if __cplusplus >= 202002L
#include <__v/stop_token.h>
#endif

namespace std
{
inline namespace __v1
{

unsigned long __this_thread() noexcept;

// [thread.thread.class]
struct __thread_start {
    void (*__run)(__thread_start *); // ends the object too
    void (*__end)(__thread_start *); // ends it without the call
};
template <class _Seq, class... _Tp> struct __thread_call;
template <size_t... __i, class... _Tp>
struct __thread_call<integer_sequence<size_t, __i...>, _Tp...>
    : __thread_start {
    tuple<_Tp...> __t;
    template <class... _Args>
    explicit __thread_call(int, _Args &&...__args)
        : __thread_start{&__call, &__no_call},
          __t(static_cast<_Args &&>(__args)...)
    {
    }
    static void __no_call(__thread_start *__s)
    {
        delete static_cast<__thread_call *>(__s);
    }
    static void __call(__thread_start *__s)
    {
        struct __ends {
            __thread_call *__p;
            ~__ends()
            {
                delete __p;
            }
            __thread_call *operator->() const noexcept
            {
                return __p;
            }
        } __p{static_cast<__thread_call *>(__s)};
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
        // (__start ends it when there is no thread)
        __start(new _Call(0, static_cast<_Fn &&>(__fn),
                          static_cast<_Args &&>(__args)...));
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
#if __cplusplus >= 202002L
// [thread.jthread.class]
class jthread
{
    stop_source __s{nostopstate};
    thread __t;
    void __finish()
    {
        if (joinable()) {
            __s.request_stop();
            __t.join();
        }
    }

  public:
    using id = thread::id;
    using native_handle_type = thread::native_handle_type;
    jthread() noexcept = default;
    template <class _Fn, class... _Args>
        requires(!__is_same(__remove_cvref(_Fn), jthread))
    explicit jthread(_Fn &&__fn, _Args &&...__args) : __s()
    {
        if constexpr (is_invocable_v<__decay(_Fn), stop_token,
                                     __decay(_Args)...>)
            __t = thread(static_cast<_Fn &&>(__fn), __s.get_token(),
                         static_cast<_Args &&>(__args)...);
        else
            __t = thread(static_cast<_Fn &&>(__fn),
                         static_cast<_Args &&>(__args)...);
    }
    ~jthread()
    {
        __finish();
    }
    jthread(const jthread &) = delete;
    jthread(jthread &&) noexcept = default;
    jthread &operator=(const jthread &) = delete;
    jthread &operator=(jthread &&__x) noexcept
    {
        if (&__x != this) {
            __finish();
            __s = static_cast<stop_source &&>(__x.__s);
            __t = static_cast<thread &&>(__x.__t);
        }
        return *this;
    }
    void swap(jthread &__x) noexcept
    {
        __s.swap(__x.__s);
        __t.swap(__x.__t);
    }
    friend void swap(jthread &__x, jthread &__y) noexcept
    {
        __x.swap(__y);
    }
    [[nodiscard]] bool joinable() const noexcept
    {
        return __t.joinable();
    }
    void join()
    {
        __t.join();
    }
    void detach()
    {
        __t.detach();
    }
    [[nodiscard]] id get_id() const noexcept
    {
        return __t.get_id();
    }
    [[nodiscard]] native_handle_type native_handle()
    {
        return __t.native_handle();
    }
    [[nodiscard]] stop_source get_stop_source() noexcept
    {
        return __s;
    }
    [[nodiscard]] stop_token get_stop_token() const noexcept
    {
        return __s.get_token();
    }
    bool request_stop() noexcept
    {
        return __s.request_stop();
    }
    [[nodiscard]] static unsigned hardware_concurrency() noexcept
    {
        return thread::hardware_concurrency();
    }
};
#endif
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