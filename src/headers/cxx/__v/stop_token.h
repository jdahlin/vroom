// <stop_token> [thread.stoptoken] (C++20).
//
// What the tokens, sources and callbacks of one request share is one object, which they count (libv++.a).
#pragma once
#include <__v/utility.h>

namespace std
{
inline namespace __v1
{

struct __stop_state;
// a callback in the list of its state
struct __stop_call {
    void (*__run)(__stop_call *) noexcept;
    __stop_call *__next, *__before;
    bool *__ended;   // while it runs: set when it ends its own object
    unsigned __when; // 0 it waits, 1 it runs, 2 it has run
};
// a counted pointer
class __stop_shared
{
    __stop_state *__s = nullptr;

  public:
    constexpr __stop_shared() noexcept = default;
    explicit __stop_shared(__stop_state *__x) noexcept : __s(__x)
    {
    }
    __stop_shared(const __stop_shared &) noexcept;
    __stop_shared(__stop_shared &&__x) noexcept : __s(__x.__s)
    {
        __x.__s = nullptr;
    }
    __stop_shared &operator=(__stop_shared __x) noexcept
    {
        __swap(__x);
        return *this;
    }
    ~__stop_shared()
    {
        if (__s)
            __drop();
    }
    void __swap(__stop_shared &__x) noexcept
    {
        __stop_state *const __old = __s;
        __s = __x.__s;
        __x.__s = __old;
    }
    bool __is(const __stop_shared &__x) const noexcept
    {
        return __s == __x.__s;
    }
    bool __requested() const noexcept;
    bool __possible() const noexcept;
    bool __add(__stop_call *) const
        noexcept; // false: it is not to be called later; it was requested, or never will be
    void __remove(__stop_call *)
        const noexcept; // waits for the end of one that another thread runs

    void __source(int) const noexcept; // one more, or less
    bool __request() const noexcept;

  private:
    void __drop() noexcept;
};

class stop_token
{
    __stop_shared __p;
    friend class stop_source;
    template <class> friend class stop_callback;
    explicit stop_token(const __stop_shared &__x) noexcept : __p(__x)
    {
    }

  public:
    stop_token() noexcept = default;
    void swap(stop_token &__x) noexcept
    {
        __p.__swap(__x.__p);
    }
    [[nodiscard]] bool stop_requested() const noexcept
    {
        return __p.__requested();
    }
    [[nodiscard]] bool stop_possible() const noexcept
    {
        return __p.__possible();
    }
    [[nodiscard]] friend bool operator==(const stop_token &__x,
                                         const stop_token &__y) noexcept
    {
        return __x.__p.__is(__y.__p);
    }
    friend void swap(stop_token &__x, stop_token &__y) noexcept
    {
        __x.swap(__y);
    }
};

struct nostopstate_t {
    explicit nostopstate_t() = default;
};
inline constexpr nostopstate_t nostopstate{};

class stop_source
{
    __stop_shared __p;

  public:
    stop_source();
    explicit stop_source(nostopstate_t) noexcept
    {
    }
    stop_source(const stop_source &__x) noexcept : __p(__x.__p)
    {
        __p.__source(1);
    }
    stop_source(stop_source &&) noexcept = default;
    stop_source &operator=(const stop_source &__x) noexcept
    {
        stop_source(__x).swap(*this);
        return *this;
    }
    stop_source &operator=(stop_source &&__x) noexcept
    {
        stop_source(static_cast<stop_source &&>(__x)).swap(*this);
        return *this;
    }
    ~stop_source()
    {
        __p.__source(-1);
    }
    void swap(stop_source &__x) noexcept
    {
        __p.__swap(__x.__p);
    }
    [[nodiscard]] stop_token get_token() const noexcept
    {
        return stop_token(__p);
    }
    [[nodiscard]] bool stop_possible() const noexcept
    {
        return !__p.__is(__stop_shared());
    }
    [[nodiscard]] bool stop_requested() const noexcept
    {
        return __p.__requested();
    }
    bool request_stop() noexcept
    {
        return __p.__request();
    }
    [[nodiscard]] friend bool operator==(const stop_source &__x,
                                         const stop_source &__y) noexcept
    {
        return __x.__p.__is(__y.__p);
    }
    friend void swap(stop_source &__x, stop_source &__y) noexcept
    {
        __x.swap(__y);
    }
};

// [stopcallback]
template <class _Callback> class [[nodiscard]] stop_callback : __stop_call
{
    static_assert(is_invocable_v<_Callback>,
                  "it is called without arguments [stopcallback.general]/2");
    static_assert(is_destructible_v<_Callback>,
                  "it is ended [stopcallback.general]/2");
    _Callback __f;
    __stop_shared __p; // empty: it is in no list
    static void __call(__stop_call *__c) noexcept
    {
        static_cast<_Callback &&>(static_cast<stop_callback *>(__c)->__f)();
    }
    void __begin() noexcept
    {
        __run = &__call;
        if (!__p.__add(this)) {
            const bool __now = __p.__requested();
            __p = __stop_shared();
            if (__now)
                __call(this);
        }
    }

  public:
    using callback_type = _Callback;
    template <class _Init>
        requires is_constructible_v<_Callback, _Init>
    explicit stop_callback(const stop_token &__t, _Init &&__x) noexcept(
        is_nothrow_constructible_v<_Callback, _Init>)
        : __f(static_cast<_Init &&>(__x)), __p(__t.__p)
    {
        __begin();
    }
    template <class _Init>
        requires is_constructible_v<_Callback, _Init>
    explicit stop_callback(stop_token &&__t, _Init &&__x) noexcept(
        is_nothrow_constructible_v<_Callback, _Init>)
        : __f(static_cast<_Init &&>(__x)),
          __p(static_cast<__stop_shared &&>(__t.__p))
    {
        __begin();
    }
    ~stop_callback()
    {
        if (!__p.__is(__stop_shared()))
            __p.__remove(this);
    }
    stop_callback(const stop_callback &) = delete;
    stop_callback &operator=(const stop_callback &) = delete;
};
template <class _Callback>
stop_callback(stop_token, _Callback) -> stop_callback<_Callback>;

} // namespace __v1
} // namespace std
