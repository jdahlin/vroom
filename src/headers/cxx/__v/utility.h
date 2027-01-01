// <utility> [utility.syn] and <initializer_list> [initializer.list.syn].
#pragma once
#include <__v/traits.h>

namespace std
{

// (the compiler makes these, so the name is its own, and the members are an address and a count)
template <class _Ep> class initializer_list
{
    const _Ep *__first = nullptr;
    size_t __count = 0;

  public:
    using value_type = _Ep;
    using reference = const _Ep &;
    using const_reference = const _Ep &;
    using size_type = size_t;
    using iterator = const _Ep *;
    using const_iterator = const _Ep *;
    constexpr initializer_list() noexcept = default;
    constexpr size_t size() const noexcept
    {
        return __count;
    }
    constexpr const _Ep *begin() const noexcept
    {
        return __first;
    }
    constexpr const _Ep *end() const noexcept
    {
        return __first + __count;
    }
};

inline namespace __v1
{

// [allocator.tag], [allocator.uses]
struct allocator_arg_t {
    explicit allocator_arg_t() = default;
};
inline constexpr allocator_arg_t allocator_arg{};

template <class _Tp, class _Al, class = void>
inline constexpr bool __uses_allocator = false;
template <class _Tp, class _Al>
inline constexpr bool
    __uses_allocator<_Tp, _Al, void_t<typename _Tp::allocator_type>> =
        __is_convertible(_Al, typename _Tp::allocator_type);
template <class _Tp, class _Al>
struct uses_allocator : bool_constant<__uses_allocator<_Tp, _Al>> {};
template <class _Tp, class _Al>
inline constexpr bool uses_allocator_v = uses_allocator<_Tp, _Al>::value;

// [allocator.uses.construction]: an object that gets the allocator, if it takes one.  <__v/uses_allocator.h> has those of
// pairs
template <class _Tp, class _Al, class... _Args>
constexpr _Tp __with_allocator(const _Al &__a, _Args &&...__args)
{
    if constexpr (__is_reference(_Tp) ||
                  !uses_allocator_v<__remove_cv(_Tp), _Al>)
        return _Tp(static_cast<_Args &&>(__args)...);
    else if constexpr (__is_constructible(_Tp, allocator_arg_t, const _Al &,
                                          _Args...))
        return _Tp(allocator_arg, __a, static_cast<_Args &&>(__args)...);
    else
        return _Tp(static_cast<_Args &&>(__args)..., __a);
}

template <class _Ep>
constexpr const _Ep *begin(initializer_list<_Ep> __list) noexcept
{
    return __list.begin();
}
template <class _Ep>
constexpr const _Ep *end(initializer_list<_Ep> __list) noexcept
{
    return __list.end();
}

// [forward]
template <class _Tp>
[[nodiscard]] constexpr _Tp &&forward(__remove_reference_t(_Tp) &__t) noexcept
{
    return static_cast<_Tp &&>(__t);
}
template <class _Tp>
[[nodiscard]] constexpr _Tp &&forward(__remove_reference_t(_Tp) &&__t) noexcept
{
    static_assert(!__is_lvalue_reference(_Tp),
                  "an rvalue is not forwarded as an lvalue [forward]/2");
    return static_cast<_Tp &&>(__t);
}
template <class _Tp>
[[nodiscard]] constexpr __remove_reference_t(_Tp) &&move(_Tp &&__t) noexcept
{
    return static_cast<__remove_reference_t(_Tp) &&>(__t);
}
template <class _Tp>
[[nodiscard]] constexpr conditional_t<!__is_nothrow_constructible(_Tp,
                                                                  _Tp &&) &&
                                          __is_constructible(_Tp, const _Tp &),
                                      const _Tp &, _Tp &&>
move_if_noexcept(_Tp &__t) noexcept
{
    return static_cast<_Tp &&>(__t);
}

// [utility.as.const]
template <class _Tp>
[[nodiscard]] constexpr const _Tp &as_const(_Tp &__t) noexcept
{
    return __t;
}
template <class _Tp> void as_const(const _Tp &&) = delete;

// [utility.exchange]
template <class _Tp, class _Up = _Tp>
constexpr _Tp
exchange(_Tp &__t,
         _Up &&__to) noexcept(__is_nothrow_constructible(_Tp, _Tp &&) &&
                              __is_nothrow_assignable(_Tp &, _Up))
{
    _Tp __old(static_cast<_Tp &&>(__t));
    __t = static_cast<_Up &&>(__to);
    return __old;
}

#if __cplusplus >= 202002L
// [utility.intcmp]: the value, not the representation.  Not for characters, bool and byte
template <class _Tp>
inline constexpr bool __is_plain_integer =
    __is_integral(_Tp) && !__is_same(_Tp, bool) && !__is_same(_Tp, char) &&
    !__is_same(_Tp, wchar_t) && !__is_same(_Tp, char8_t) &&
    !__is_same(_Tp, char16_t) && !__is_same(_Tp, char32_t) &&
    !__is_const(_Tp) && !__is_volatile(_Tp);
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_equal(_Tp __t, _Up __u) noexcept
{
    if constexpr (__is_signed(_Tp) == __is_signed(_Up))
        return __t == __u;
    else if constexpr (__is_signed(_Tp))
        return __t >= 0 && static_cast<__make_unsigned(_Tp)>(__t) == __u;
    else
        return __u >= 0 && __t == static_cast<__make_unsigned(_Up)>(__u);
}
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_less(_Tp __t, _Up __u) noexcept
{
    if constexpr (__is_signed(_Tp) == __is_signed(_Up))
        return __t < __u;
    else if constexpr (__is_signed(_Tp))
        return __t < 0 || static_cast<__make_unsigned(_Tp)>(__t) < __u;
    else
        return __u >= 0 && __t < static_cast<__make_unsigned(_Up)>(__u);
}
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_not_equal(_Tp __t, _Up __u) noexcept
{
    return !__v1::cmp_equal(__t, __u);
}
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_greater(_Tp __t, _Up __u) noexcept
{
    return __v1::cmp_less(__u, __t);
}
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_less_equal(_Tp __t, _Up __u) noexcept
{
    return !__v1::cmp_less(__u, __t);
}
template <class _Tp, class _Up>
    requires(__is_plain_integer<_Tp> && __is_plain_integer<_Up>)
constexpr bool cmp_greater_equal(_Tp __t, _Up __u) noexcept
{
    return !__v1::cmp_less(__t, __u);
}
template <class _Rp, class _Tp>
    requires(__is_plain_integer<_Rp> && __is_plain_integer<_Tp>)
constexpr bool in_range(_Tp __t) noexcept
{
    return __v1::cmp_equal(static_cast<_Rp>(__t), __t);
}
#endif

#if __cplusplus > 202002L
template <class _Tp>
constexpr __underlying_type(_Tp) to_underlying(_Tp __t) noexcept
{
    return static_cast<__underlying_type(_Tp)>(__t);
}
[[noreturn]] inline void unreachable()
{
    __builtin_unreachable();
}
#endif

// [intseq]
template <class _Tp, _Tp... __i> struct integer_sequence {
    static_assert(__is_integral(_Tp),
                  "integer_sequence is of integers [intseq.intseq]/1");
    using value_type = _Tp;
    static constexpr size_t size() noexcept
    {
        return sizeof...(__i);
    }
};
template <size_t... __i>
using index_sequence = integer_sequence<size_t, __i...>;
template <class _Tp, _Tp __n>
using make_integer_sequence = __make_integer_seq<integer_sequence, _Tp, __n>;
template <size_t __n>
using make_index_sequence = __make_integer_seq<integer_sequence, size_t, __n>;
template <class... _Tp>
using index_sequence_for = make_index_sequence<sizeof...(_Tp)>;

// [utility.inplace], [pair.piecewise]
struct piecewise_construct_t {
    explicit piecewise_construct_t() = default;
};
inline constexpr piecewise_construct_t piecewise_construct{};
struct in_place_t {
    explicit in_place_t() = default;
};
inline constexpr in_place_t in_place{};
template <class _Tp> struct in_place_type_t {
    explicit in_place_type_t() = default;
};
template <class _Tp> inline constexpr in_place_type_t<_Tp> in_place_type{};
template <class _Tp> inline constexpr bool __is_in_place = false;
template <class _Tp>
inline constexpr bool __is_in_place<in_place_type_t<_Tp>> = true;
template <size_t __i> struct in_place_index_t {
    explicit in_place_index_t() = default;
};
template <size_t __i> inline constexpr in_place_index_t<__i> in_place_index{};

// what a pair or a tuple made from a value holds [pairs.spec]/5, [refwrap.unwrapref]
template <class> class reference_wrapper;
template <class _Tp> struct __unwrap {
    using type = _Tp;
};
template <class _Tp> struct __unwrap<reference_wrapper<_Tp>> {
    using type = _Tp &;
};
template <class _Tp>
using __unwrap_decay = typename __unwrap<__decay(_Tp)>::type;
#if __cplusplus >= 202002L
template <class _Tp> struct unwrap_reference : __unwrap<_Tp> {};
template <class _Tp> using unwrap_reference_t = typename __unwrap<_Tp>::type;
template <class _Tp> struct unwrap_ref_decay : __unwrap<__decay(_Tp)> {};
template <class _Tp> using unwrap_ref_decay_t = __unwrap_decay<_Tp>;
#endif

// T x = {} is well-formed: decides whether a default constructor is explicit
template <class _Tp> void __take(_Tp);
template <class _Tp, class = void>
inline constexpr bool __implicit_default = false;
template <class _Tp>
inline constexpr bool __implicit_default<_Tp, decltype(__v1::__take<_Tp>({}))> =
    true;

// a parameter that is not deduced (type_identity_t, which C++17 does not have)
template <class _Tp> using __type_identity_t = typename __type_is<_Tp>::type;

// the parameter of an assignment that is not there
struct __nothing {
    __nothing() = delete;
};

// [tuple.helper]
template <class...> class tuple;
template <class> struct tuple_size;
template <class _Tp, class = void> struct __tuple_size_cv {};
template <class _Tp>
struct __tuple_size_cv<_Tp, void_t<decltype(tuple_size<_Tp>::value)>>
    : integral_constant<size_t, tuple_size<_Tp>::value> {};
template <class _Tp> struct tuple_size<const _Tp> : __tuple_size_cv<_Tp> {};
template <class _Tp> struct tuple_size<volatile _Tp> : __tuple_size_cv<_Tp> {};
template <class _Tp>
struct tuple_size<const volatile _Tp> : __tuple_size_cv<_Tp> {};
template <class _Tp>
inline constexpr size_t tuple_size_v = tuple_size<_Tp>::value;
template <size_t, class> struct tuple_element;
template <size_t __i, class _Tp>
using tuple_element_t = typename tuple_element<__i, _Tp>::type;
template <size_t __i, class _Tp> struct tuple_element<__i, const _Tp> {
    using type = const typename tuple_element<__i, _Tp>::type;
};
template <size_t __i, class _Tp> struct tuple_element<__i, volatile _Tp> {
    using type = volatile typename tuple_element<__i, _Tp>::type;
};
template <size_t __i, class _Tp> struct tuple_element<__i, const volatile _Tp> {
    using type = const volatile typename tuple_element<__i, _Tp>::type;
};

} // namespace __v1
} // namespace std

#if __cplusplus >= 202002L
#include <__v/compare.h>
#endif
#include <__v/pair.h>
