// pair [pairs].  Part of <utility>; included by __v/utility.h alone.
//
// Not here yet: what C++23 adds (construction from a tuple or an array, assignment to a const pair).
#pragma once

namespace std
{
inline namespace __v1
{

// (for a map's element: the key, and the arguments of what it maps to)
struct __key_then {
    explicit __key_then() = default; // ({} of a program is no tag)
};

// (the members are what two functions return, made in place)
struct __from_calls {
    explicit __from_calls() = default;
};

template <class _T1, class _T2> struct pair {
    using first_type = _T1;
    using second_type = _T2;
    _T1 first;
    _T2 second;

    pair(const pair &) = default;
    pair(pair &&) = default;

    template <class _U1 = _T1, class _U2 = _T2,
              enable_if_t<__is_constructible(_U1) && __is_constructible(_U2),
                          int> = 0>
    constexpr explicit(!__implicit_default<_U1> || !__implicit_default<_U2>)
        pair() noexcept(__is_nothrow_constructible(_T1) &&
                        __is_nothrow_constructible(_T2))
        : first(), second()
    {
    }
    template <class _U1 = _T1, class _U2 = _T2,
              enable_if_t<__is_constructible(_U1, const _U1 &) &&
                              __is_constructible(_U2, const _U2 &),
                          int> = 0>
    constexpr explicit(!__is_convertible(const _U1 &, _U1) ||
                       !__is_convertible(const _U2 &, _U2))
        pair(const _T1 &__x, const _T2 &__y) noexcept(
            __is_nothrow_constructible(_T1, const _T1 &) &&
            __is_nothrow_constructible(_T2, const _T2 &))
        : first(__x), second(__y)
    {
    }
    template <class _U1 = _T1, class _U2 = _T2,
              enable_if_t<__is_constructible(_T1, _U1 &&) &&
                              __is_constructible(_T2, _U2 &&),
                          int> = 0>
    constexpr explicit(!__is_convertible(_U1 &&, _T1) ||
                       !__is_convertible(_U2 &&, _T2))
        pair(_U1 &&__x,
             _U2 &&__y) noexcept(__is_nothrow_constructible(_T1, _U1 &&) &&
                                 __is_nothrow_constructible(_T2, _U2 &&))
        : first(static_cast<_U1 &&>(__x)), second(static_cast<_U2 &&>(__y))
    {
    }
    template <class _U1, class _U2,
              enable_if_t<__is_constructible(_T1, const _U1 &) &&
                              __is_constructible(_T2, const _U2 &),
                          int> = 0>
    constexpr explicit(!__is_convertible(const _U1 &, _T1) ||
                       !__is_convertible(const _U2 &, _T2))
        pair(const pair<_U1, _U2> &__p) noexcept(
            __is_nothrow_constructible(_T1, const _U1 &) &&
            __is_nothrow_constructible(_T2, const _U2 &))
        : first(__p.first), second(__p.second)
    {
    }
    template <class _U1, class _U2,
              enable_if_t<__is_constructible(_T1, _U1 &&) &&
                              __is_constructible(_T2, _U2 &&),
                          int> = 0>
    constexpr explicit(!__is_convertible(_U1 &&, _T1) ||
                       !__is_convertible(_U2 &&, _T2))
        pair(pair<_U1, _U2> &&__p) noexcept(
            __is_nothrow_constructible(_T1, _U1 &&) &&
            __is_nothrow_constructible(_T2, _U2 &&))
        : first(static_cast<_U1 &&>(__p.first)),
          second(static_cast<_U2 &&>(__p.second))
    {
    }
    template <class _Key, class... _Args>
    constexpr pair(__key_then, _Key &&__k, _Args &&...__args)
        : first(static_cast<_Key &&>(__k)),
          second(static_cast<_Args &&>(__args)...)
    {
    }
    template <class _F1, class _F2>
    constexpr pair(__from_calls, const _F1 &__f1, const _F2 &__f2)
        : first(__f1()), second(__f2())
    {
    }
    // (defined in <tuple>: a program that calls it has tuples)
    template <class... _A1, class... _A2>
    constexpr pair(piecewise_construct_t, tuple<_A1...> __a1,
                   tuple<_A2...> __a2)
        : pair(__a1, __a2, index_sequence_for<_A1...>{},
               index_sequence_for<_A2...>{})
    {
    }

    // [pairs.pair]/22: a pair of references assigns through them, so these are written out.  One that the members do
    // not allow takes a type that nothing is, which leaves the implicit one, and that is deleted
    constexpr pair &
    operator=(conditional_t<
              __is_assignable(__add_lvalue_reference(_T1), const _T1 &) &&
                  __is_assignable(__add_lvalue_reference(_T2), const _T2 &),
              pair, __nothing> const &__p)
    {
        first = __p.first;
        second = __p.second;
        return *this;
    }
    constexpr pair &operator=(
        conditional_t<__is_assignable(__add_lvalue_reference(_T1), _T1 &&) &&
                          __is_assignable(__add_lvalue_reference(_T2), _T2 &&),
                      pair, __nothing>
            &&__p) noexcept(__is_nothrow_assignable(_T1 &, _T1 &&) &&
                            __is_nothrow_assignable(_T2 &, _T2 &&))
    {
        first = static_cast<_T1 &&>(__p.first);
        second = static_cast<_T2 &&>(__p.second);
        return *this;
    }
    template <class _U1, class _U2,
              enable_if_t<__is_assignable(_T1 &, const _U1 &) &&
                              __is_assignable(_T2 &, const _U2 &),
                          int> = 0>
    constexpr pair &operator=(const pair<_U1, _U2> &__p)
    {
        first = __p.first;
        second = __p.second;
        return *this;
    }
    template <class _U1, class _U2,
              enable_if_t<__is_assignable(_T1 &, _U1 &&) &&
                              __is_assignable(_T2 &, _U2 &&),
                          int> = 0>
    constexpr pair &operator=(pair<_U1, _U2> &&__p)
    {
        first = static_cast<_U1 &&>(__p.first);
        second = static_cast<_U2 &&>(__p.second);
        return *this;
    }

    constexpr void swap(pair &__p) noexcept(is_nothrow_swappable_v<_T1> &&
                                            is_nothrow_swappable_v<_T2>)
    {
        using __v1::swap;
        swap(first, __p.first);
        swap(second, __p.second);
    }

  private:
    template <class _Tuple1, class _Tuple2, size_t... __i, size_t... __j>
    constexpr pair(_Tuple1 &__a1, _Tuple2 &__a2, index_sequence<__i...>,
                   index_sequence<__j...>);
};

template <class _T1, class _T2> pair(_T1, _T2) -> pair<_T1, _T2>;

// [pairs.spec]
template <class _T1, class _T2, class _U1, class _U2>
constexpr bool operator==(const pair<_T1, _T2> &__x, const pair<_U1, _U2> &__y)
{
    return __x.first == __y.first && __x.second == __y.second;
}
#if __cplusplus >= 202002L
template <class _T1, class _T2, class _U1, class _U2>
constexpr common_comparison_category_t<__synth_result<_T1, _U1>,
                                       __synth_result<_T2, _U2>>
operator<=>(const pair<_T1, _T2> &__x, const pair<_U1, _U2> &__y)
{
    if (auto __c = __v1::__synth_three_way(__x.first, __y.first); __c != 0)
        return __c;
    return __v1::__synth_three_way(__x.second, __y.second);
}
#else
template <class _T1, class _T2>
constexpr bool operator!=(const pair<_T1, _T2> &__x, const pair<_T1, _T2> &__y)
{
    return !(__x == __y);
}
template <class _T1, class _T2>
constexpr bool operator<(const pair<_T1, _T2> &__x, const pair<_T1, _T2> &__y)
{
    return __x.first < __y.first ||
           (!(__y.first < __x.first) && __x.second < __y.second);
}
template <class _T1, class _T2>
constexpr bool operator>(const pair<_T1, _T2> &__x, const pair<_T1, _T2> &__y)
{
    return __y < __x;
}
template <class _T1, class _T2>
constexpr bool operator<=(const pair<_T1, _T2> &__x, const pair<_T1, _T2> &__y)
{
    return !(__y < __x);
}
template <class _T1, class _T2>
constexpr bool operator>=(const pair<_T1, _T2> &__x, const pair<_T1, _T2> &__y)
{
    return !(__x < __y);
}
#endif

template <class _T1, class _T2>
constexpr enable_if_t<is_swappable_v<_T1> && is_swappable_v<_T2>>
swap(pair<_T1, _T2> &__x, pair<_T1, _T2> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}

template <class _T1, class _T2>
constexpr pair<__unwrap_decay<_T1>, __unwrap_decay<_T2>> make_pair(_T1 &&__x,
                                                                   _T2 &&__y)
{
    return pair<__unwrap_decay<_T1>, __unwrap_decay<_T2>>(
        static_cast<_T1 &&>(__x), static_cast<_T2 &&>(__y));
}

// [pair.astuple]
template <class _T1, class _T2>
struct tuple_size<pair<_T1, _T2>> : integral_constant<size_t, 2> {};
template <size_t __i, class _T1, class _T2>
struct tuple_element<__i, pair<_T1, _T2>> {
    static_assert(__i < 2, "a pair has two elements [pair.astuple]/1");
    using type = __type_pack_element<__i, _T1, _T2>;
};
template <size_t __i, class _T1, class _T2>
constexpr __type_pack_element<__i, _T1, _T2> &get(pair<_T1, _T2> &__p) noexcept
{
    if constexpr (__i == 0)
        return __p.first;
    else
        return __p.second;
}
template <size_t __i, class _T1, class _T2>
constexpr const __type_pack_element<__i, _T1, _T2> &
get(const pair<_T1, _T2> &__p) noexcept
{
    if constexpr (__i == 0)
        return __p.first;
    else
        return __p.second;
}
template <size_t __i, class _T1, class _T2>
constexpr __type_pack_element<__i, _T1, _T2> &&
get(pair<_T1, _T2> &&__p) noexcept
{
    if constexpr (__i == 0)
        return static_cast<_T1 &&>(__p.first);
    else
        return static_cast<_T2 &&>(__p.second);
}
template <size_t __i, class _T1, class _T2>
constexpr const __type_pack_element<__i, _T1, _T2> &&
get(const pair<_T1, _T2> &&__p) noexcept
{
    if constexpr (__i == 0)
        return static_cast<const _T1 &&>(__p.first);
    else
        return static_cast<const _T2 &&>(__p.second);
}
template <class _T1, class _T2> constexpr _T1 &get(pair<_T1, _T2> &__p) noexcept
{
    return __p.first;
}
template <class _T1, class _T2>
constexpr const _T1 &get(const pair<_T1, _T2> &__p) noexcept
{
    return __p.first;
}
template <class _T1, class _T2>
constexpr _T1 &&get(pair<_T1, _T2> &&__p) noexcept
{
    return static_cast<_T1 &&>(__p.first);
}
template <class _T1, class _T2>
constexpr const _T1 &&get(const pair<_T1, _T2> &&__p) noexcept
{
    return static_cast<const _T1 &&>(__p.first);
}
template <class _T2, class _T1> constexpr _T2 &get(pair<_T1, _T2> &__p) noexcept
{
    return __p.second;
}
template <class _T2, class _T1>
constexpr const _T2 &get(const pair<_T1, _T2> &__p) noexcept
{
    return __p.second;
}
template <class _T2, class _T1>
constexpr _T2 &&get(pair<_T1, _T2> &&__p) noexcept
{
    return static_cast<_T2 &&>(__p.second);
}
template <class _T2, class _T1>
constexpr const _T2 &&get(const pair<_T1, _T2> &&__p) noexcept
{
    return static_cast<const _T2 &&>(__p.second);
}

} // namespace __v1
} // namespace std
