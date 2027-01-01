// <optional> [optional.syn].
//
// Not here yet: the monadic operations for optional<T &> (C++26).
#pragma once
#include <__v/exception.h>
#include <__v/memory.h>
#include <__v/string_view.h>

namespace std
{
inline namespace __v1
{

struct nullopt_t {
    struct __tag {};
    constexpr explicit nullopt_t(__tag, __tag) noexcept
    {
    }
};
inline constexpr nullopt_t nullopt{nullopt_t::__tag{}, nullopt_t::__tag{}};

class bad_optional_access : public exception
{
  public:
    bad_optional_access() noexcept
    {
    }
    bad_optional_access(const bad_optional_access &) noexcept = default;
    bad_optional_access &
    operator=(const bad_optional_access &) noexcept = default;
    ~bad_optional_access() noexcept override;
    const char *what() const noexcept override;
};

template <class _Tp> class optional;
template <class _Tp> inline constexpr bool __is_optional = false;
template <class _Tp> inline constexpr bool __is_optional<optional<_Tp>> = true;
// whether an optional<T> is made from an optional<U> by what it holds, and not by T's own conversion from it
// [optional.ctor]/23
template <class _Tp, class _Opt>
inline constexpr bool __takes_optional =
    __is_same(__remove_cv(_Tp), bool) ||
    (!__is_constructible(_Tp, _Opt &) && !__is_constructible(_Tp, _Opt &&) &&
     !__is_convertible(_Opt &, _Tp) && !__is_convertible(_Opt &&, _Tp));

template <class _Tp> class optional
{
    static_assert(!__is_reference(_Tp) && !__is_array(_Tp) &&
                      !__is_same(__remove_cv(_Tp), nullopt_t) &&
                      !__is_same(__remove_cv(_Tp), in_place_t) &&
                      __is_destructible(_Tp),
                  "an optional is of an object type [optional.optional]/3");
    union {
        char __none;
        __remove_const(_Tp) __v;
    };
    bool __has;

    static constexpr bool __copies = __is_constructible(_Tp, const _Tp &),
                          __moves = __is_constructible(_Tp, _Tp &&),
                          __ends = __is_trivially_destructible(_Tp);

    template <class... _Args> _VXX_CONSTEXPR20 void __make(_Args &&...__args)
    {
        ::new (const_cast<void *>(static_cast<const volatile void *>(
            __builtin_addressof(__v)))) _Tp(static_cast<_Args &&>(__args)...);
        __has = true;
    }
    template <class _Opt> _VXX_CONSTEXPR20 void __assign(_Opt &&__x)
    {
        if (!__x.has_value())
            reset();
        else if (__has)
            __v = *static_cast<_Opt &&>(__x);
        else
            __make(*static_cast<_Opt &&>(__x));
    }

  public:
    using value_type = _Tp;

    constexpr optional() noexcept : __none(), __has(false)
    {
    }
    constexpr optional(nullopt_t) noexcept : __none(), __has(false)
    {
    }
    constexpr optional(const optional &)
        __requires(__is_trivially_constructible(_Tp, const _Tp &)) = default;
    _VXX_CONSTEXPR20 optional(const optional &__x)
        __requires(__copies && !__is_trivially_constructible(_Tp, const _Tp &))
        : __none(), __has(false)
    {
        if (__x.__has)
            __make(__x.__v);
    }
    constexpr optional(optional &&)
        __requires(__is_trivially_constructible(_Tp, _Tp &&)) = default;
    _VXX_CONSTEXPR20
    optional(optional &&__x) noexcept(__is_nothrow_constructible(_Tp, _Tp &&))
        __requires(__moves && !__is_trivially_constructible(_Tp, _Tp &&))
        : __none(), __has(false)
    {
        if (__x.__has)
            __make(static_cast<_Tp &&>(__x.__v));
    }
    template <class... _Args,
              enable_if_t<__is_constructible(_Tp, _Args...), int> = 0>
    constexpr explicit optional(in_place_t, _Args &&...__args)
        : __v(static_cast<_Args &&>(__args)...), __has(true)
    {
    }
    template <
        class _Up, class... _Args,
        enable_if_t<__is_constructible(_Tp, initializer_list<_Up> &, _Args...),
                    int> = 0>
    constexpr explicit optional(in_place_t, initializer_list<_Up> __l,
                                _Args &&...__args)
        : __v(__l, static_cast<_Args &&>(__args)...), __has(true)
    {
    }
    template <class _Up = __remove_cv(_Tp),
              enable_if_t<!__is_same(__remove_cvref(_Up), in_place_t) &&
                              !__is_same(__remove_cvref(_Up), optional) &&
                              __is_constructible(_Tp, _Up) &&
                              !(__is_same(__remove_cv(_Tp), bool) &&
                                __is_optional<__remove_cvref(_Up)>),
                          int> = 0>
    constexpr explicit(!__is_convertible(_Up, _Tp)) optional(_Up &&__u)
        : __v(static_cast<_Up &&>(__u)), __has(true)
    {
    }
    template <class _Up,
              enable_if_t<!__is_same(_Up, _Tp) &&
                              __is_constructible(_Tp, const _Up &) &&
                              __takes_optional<_Tp, const optional<_Up>>,
                          int> = 0>
    _VXX_CONSTEXPR20 explicit(!__is_convertible(const _Up &, _Tp))
        optional(const optional<_Up> &__x)
        : __none(), __has(false)
    {
        if (__x.has_value())
            __make(*__x);
    }
    template <class _Up, enable_if_t<!__is_same(_Up, _Tp) &&
                                         __is_constructible(_Tp, _Up) &&
                                         __takes_optional<_Tp, optional<_Up>>,
                                     int> = 0>
    _VXX_CONSTEXPR20 explicit(!__is_convertible(_Up, _Tp))
        optional(optional<_Up> &&__x)
        : __none(), __has(false)
    {
        if (__x.has_value())
            __make(*static_cast<optional<_Up> &&>(__x));
    }
    ~optional() __requires(__is_trivially_destructible(_Tp)) = default;
    _VXX_CONSTEXPR20 ~optional() __requires(!__is_trivially_destructible(_Tp))
    {
        if (__has)
            __v.~_Tp();
    }

    _VXX_CONSTEXPR20 optional &operator=(nullopt_t) noexcept
    {
        reset();
        return *this;
    }
    constexpr optional &operator=(const optional &)
        __requires(__ends &&__is_trivially_constructible(_Tp, const _Tp &) &&
                   __is_trivially_assignable(_Tp &, const _Tp &)) = default;
    _VXX_CONSTEXPR20 optional &operator=(const optional &__x)
        __requires(__copies &&__is_assignable(_Tp &, const _Tp &) &&
                   !(__ends && __is_trivially_constructible(_Tp, const _Tp &) &&
                     __is_trivially_assignable(_Tp &, const _Tp &)))
    {
        __assign(__x);
        return *this;
    }
    constexpr optional &operator=(optional &&)
        __requires(__ends &&__is_trivially_constructible(_Tp, _Tp &&) &&
                   __is_trivially_assignable(_Tp &, _Tp &&)) = default;
    _VXX_CONSTEXPR20 optional &
    operator=(optional &&__x) noexcept(__is_nothrow_assignable(_Tp &, _Tp &&) &&
                                       __is_nothrow_constructible(_Tp, _Tp &&))
        __requires(__moves &&__is_assignable(_Tp &, _Tp &&) &&
                   !(__ends && __is_trivially_constructible(_Tp, _Tp &&) &&
                     __is_trivially_assignable(_Tp &, _Tp &&)))
    {
        __assign(static_cast<optional &&>(__x));
        return *this;
    }
    template <
        class _Up = __remove_cv(_Tp),
        enable_if_t<!__is_same(__remove_cvref(_Up), optional) &&
                        !(__is_scalar(_Tp) && __is_same(_Tp, __decay(_Up))) &&
                        __is_constructible(_Tp, _Up) &&
                        __is_assignable(_Tp &, _Up),
                    int> = 0>
    _VXX_CONSTEXPR20 optional &operator=(_Up &&__u)
    {
        if (__has)
            __v = static_cast<_Up &&>(__u);
        else
            __make(static_cast<_Up &&>(__u));
        return *this;
    }
    template <class _Up,
              enable_if_t<!__is_same(_Up, _Tp) &&
                              __is_constructible(_Tp, const _Up &) &&
                              __is_assignable(_Tp &, const _Up &) &&
                              __takes_optional<_Tp, const optional<_Up>> &&
                              !__is_assignable(_Tp &, const optional<_Up> &),
                          int> = 0>
    _VXX_CONSTEXPR20 optional &operator=(const optional<_Up> &__x)
    {
        __assign(__x);
        return *this;
    }
    template <class _Up, enable_if_t<!__is_same(_Up, _Tp) &&
                                         __is_constructible(_Tp, _Up) &&
                                         __is_assignable(_Tp &, _Up) &&
                                         __takes_optional<_Tp, optional<_Up>> &&
                                         !__is_assignable(_Tp &, optional<_Up>),
                                     int> = 0>
    _VXX_CONSTEXPR20 optional &operator=(optional<_Up> &&__x)
    {
        __assign(static_cast<optional<_Up> &&>(__x));
        return *this;
    }
    template <class... _Args,
              enable_if_t<__is_constructible(_Tp, _Args...), int> = 0>
    _VXX_CONSTEXPR20 _Tp &emplace(_Args &&...__args)
    {
        reset();
        __make(static_cast<_Args &&>(__args)...);
        return __v;
    }
    template <
        class _Up, class... _Args,
        enable_if_t<__is_constructible(_Tp, initializer_list<_Up> &, _Args...),
                    int> = 0>
    _VXX_CONSTEXPR20 _Tp &emplace(initializer_list<_Up> __l, _Args &&...__args)
    {
        reset();
        __make(__l, static_cast<_Args &&>(__args)...);
        return __v;
    }
    _VXX_CONSTEXPR20 void
    swap(optional &__x) noexcept(__is_nothrow_constructible(_Tp, _Tp &&) &&
                                 is_nothrow_swappable_v<_Tp>)
    {
        if (__has && __x.__has) {
            using __v1::swap;
            swap(__v, __x.__v);
        } else if (__has) {
            __x.__make(static_cast<_Tp &&>(__v));
            reset();
        } else if (__x.__has) {
            __make(static_cast<_Tp &&>(__x.__v));
            __x.reset();
        }
    }

    constexpr const _Tp *operator->() const noexcept
    {
        return __builtin_addressof(__v);
    }
    constexpr _Tp *operator->() noexcept
    {
        return __builtin_addressof(__v);
    }
    constexpr const _Tp &operator*() const & noexcept
    {
        return __v;
    }
    constexpr _Tp &operator*() & noexcept
    {
        return __v;
    }
    constexpr const _Tp &&operator*() const && noexcept
    {
        return static_cast<const _Tp &&>(__v);
    }
    constexpr _Tp &&operator*() && noexcept
    {
        return static_cast<_Tp &&>(__v);
    }
    constexpr explicit operator bool() const noexcept
    {
        return __has;
    }
    constexpr bool has_value() const noexcept
    {
        return __has;
    }
    constexpr const _Tp &value() const &
    {
        if (!__has)
            __v1::__throw_bad_optional_access();
        return __v;
    }
    constexpr _Tp &value() &
    {
        if (!__has)
            __v1::__throw_bad_optional_access();
        return __v;
    }
    constexpr _Tp &&value() &&
    {
        if (!__has)
            __v1::__throw_bad_optional_access();
        return static_cast<_Tp &&>(__v);
    }
    constexpr const _Tp &&value() const &&
    {
        if (!__has)
            __v1::__throw_bad_optional_access();
        return static_cast<const _Tp &&>(__v);
    }
    template <class _Up = __remove_cv(_Tp)>
    constexpr _Tp value_or(_Up &&__u) const &
    {
        return __has ? __v : static_cast<_Tp>(static_cast<_Up &&>(__u));
    }
    template <class _Up = __remove_cv(_Tp)> constexpr _Tp value_or(_Up &&__u) &&
    {
        return __has ? static_cast<_Tp &&>(__v)
                     : static_cast<_Tp>(static_cast<_Up &&>(__u));
    }
#if __cplusplus > 202002L
    // [optional.monadic]
#define _VXX_MONADIC(__qualifiers, _Ref)                                       \
    template <class _Fn> constexpr auto and_then(_Fn &&__fn) __qualifiers      \
    {                                                                          \
        using _Rp = __remove_cvref(invoke_result_t<_Fn, _Ref>);                \
        static_assert(__is_optional<_Rp>);                                     \
        if (__has)                                                             \
            return __builtin_invoke(static_cast<_Fn &&>(__fn),                 \
                                    static_cast<_Ref>(__v));                   \
        return _Rp();                                                          \
    }                                                                          \
    template <class _Fn> constexpr auto transform(_Fn &&__fn) __qualifiers     \
    {                                                                          \
        using _Rp = __remove_cv(invoke_result_t<_Fn, _Ref>);                   \
        if (__has)                                                             \
            return optional<_Rp>(in_place,                                     \
                                 __builtin_invoke(static_cast<_Fn &&>(__fn),   \
                                                  static_cast<_Ref>(__v)));    \
        return optional<_Rp>();                                                \
    }
    _VXX_MONADIC(&, _Tp &)
    _VXX_MONADIC(const &, const _Tp &)
    _VXX_MONADIC(&&, _Tp &&)
    _VXX_MONADIC(const &&, const _Tp &&)
#undef _VXX_MONADIC
    template <class _Fn> constexpr optional or_else(_Fn &&__fn) const &
    {
        return __has ? *this : static_cast<_Fn &&>(__fn)();
    }
    template <class _Fn> constexpr optional or_else(_Fn &&__fn) &&
    {
        return __has ? static_cast<optional &&>(*this)
                     : static_cast<_Fn &&>(__fn)();
    }
#endif
    _VXX_CONSTEXPR20 void reset() noexcept
    {
        if (__has) {
            __v.~_Tp();
            __has = false;
        }
    }
};
template <class _Tp> optional(_Tp) -> optional<_Tp>;
template <class _Tp>
inline constexpr bool __is_relocatable<optional<_Tp>> = __is_relocatable<_Tp>;

// [optional.relops], [optional.comp.with.t]
#define _VXX_COMPARE(__op, __both, __only_x, __only_y)                         \
    template <class _Tp, class _Up>                                            \
    constexpr auto operator __op(const optional<_Tp> &__x,                     \
                                 const optional<_Up> &__y)                     \
        ->decltype(static_cast<bool>(*__x __op * __y))                         \
    {                                                                          \
        if (__x.has_value() && __y.has_value())                                \
            return static_cast<bool>(*__x __op * __y);                         \
        return __x.has_value() ? __only_x                                      \
                               : (__y.has_value() ? __only_y : __both);        \
    }                                                                          \
    template <class _Tp, class _Up,                                            \
              enable_if_t<!__is_optional<_Up> && !__is_same(_Up, nullopt_t),   \
                          int> = 0>                                            \
    constexpr auto operator __op(const optional<_Tp> &__x, const _Up &__u)     \
        ->decltype(static_cast<bool>(*__x __op __u))                           \
    {                                                                          \
        return __x.has_value() ? static_cast<bool>(*__x __op __u) : __only_y;  \
    }                                                                          \
    template <class _Tp, class _Up,                                            \
              enable_if_t<!__is_optional<_Up> && !__is_same(_Up, nullopt_t),   \
                          int> = 0>                                            \
    constexpr auto operator __op(const _Up &__u, const optional<_Tp> &__x)     \
        ->decltype(static_cast<bool>(__u __op * __x))                          \
    {                                                                          \
        return __x.has_value() ? static_cast<bool>(__u __op * __x) : __only_x; \
    }
_VXX_COMPARE(==, true, false, false)
_VXX_COMPARE(!=, false, true, true)
_VXX_COMPARE(<, false, false, true)
_VXX_COMPARE(>, false, true, false)
_VXX_COMPARE(<=, true, false, true)
_VXX_COMPARE(>=, true, true, false)
#undef _VXX_COMPARE
template <class _Tp>
constexpr bool operator==(const optional<_Tp> &__x, nullopt_t) noexcept
{
    return !__x.has_value();
}
#if __cplusplus >= 202002L
template <class _Tp>
constexpr strong_ordering operator<=>(const optional<_Tp> &__x,
                                      nullopt_t) noexcept
{
    return __x.has_value() <=> false;
}
#else
template <class _Tp>
constexpr bool operator==(nullopt_t, const optional<_Tp> &__x) noexcept
{
    return !__x.has_value();
}
template <class _Tp>
constexpr bool operator!=(const optional<_Tp> &__x, nullopt_t) noexcept
{
    return __x.has_value();
}
template <class _Tp>
constexpr bool operator!=(nullopt_t, const optional<_Tp> &__x) noexcept
{
    return __x.has_value();
}
#endif

template <class _Tp>
_VXX_CONSTEXPR20
    enable_if_t<__is_constructible(_Tp, _Tp &&) && is_swappable_v<_Tp>>
    swap(optional<_Tp> &__x,
         optional<_Tp> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}
template <class _Tp> constexpr optional<__decay(_Tp)> make_optional(_Tp &&__t)
{
    return optional<__decay(_Tp)>(static_cast<_Tp &&>(__t));
}
template <class _Tp, class... _Args>
constexpr optional<_Tp> make_optional(_Args &&...__args)
{
    return optional<_Tp>(in_place, static_cast<_Args &&>(__args)...);
}
template <class _Tp, class _Up, class... _Args>
constexpr optional<_Tp> make_optional(initializer_list<_Up> __l,
                                      _Args &&...__args)
{
    return optional<_Tp>(in_place, __l, static_cast<_Args &&>(__args)...);
}
template <class _Tp> struct hash<optional<_Tp>> {
    size_t operator()(const optional<_Tp> &__x) const
    {
        return __x.has_value() ? hash<__remove_const(_Tp)>()(*__x)
                               : static_cast<size_t>(-3333);
    }
};

} // namespace __v1
} // namespace std
