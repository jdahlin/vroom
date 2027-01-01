// <tuple> [tuple.syn].
//
// Flat: a tuple derives from one leaf for each element, which the number and the type name, so an element is found by
// one conversion to a base class.
//
// Not here yet: the constructors with an allocator, and what C++23 adds (tuple-like, assignment to a const tuple).
#pragma once
#include <__v/utility.h>

namespace std
{
inline namespace __v1
{

struct allocator_arg_t {
    explicit allocator_arg_t() = default;
};
inline constexpr allocator_arg_t allocator_arg{};

struct __each {}; // each element gets a value of its own
template <class... _Ref>
struct __as {
}; // each gets another tuple's element, as a _Ref: const U &, or U &&

template <size_t __i, class _Tp> struct __leaf {
    [[__no_unique_address__]] _Tp __value;
    constexpr __leaf() : __value()
    {
    }
    template <class _Up>
    constexpr __leaf(__each, _Up &&__u) : __value(static_cast<_Up &&>(__u))
    {
    }
};

template <class _Index, class... _Tp> struct __leaves;
template <size_t... __i, class... _Tp>
struct __leaves<index_sequence<__i...>, _Tp...> : __leaf<__i, _Tp>... {
    constexpr __leaves() = default;
    template <class... _Up>
    constexpr __leaves(__each __e, _Up &&...__u)
        : __leaf<__i, _Tp>(__e, static_cast<_Up &&>(__u))...
    {
    }
    template <class... _Ref, class _From>
    constexpr __leaves(__as<_Ref...>, _From &__from)
        : __leaf<__i, _Tp>(__each{},
                           static_cast<_Ref>(__from.template __at<__i>()))...
    {
    }
    template <class... _Ref, class _From>
    constexpr void __assign(__as<_Ref...>, _From &__from)
    {
        (static_cast<void>(__leaf<__i, _Tp>::__value =
                               static_cast<_Ref>(__from.template __at<__i>())),
         ...);
    }
    constexpr void __swap_with(__leaves &__other)
    {
        using __v1::swap;
        (swap(__leaf<__i, _Tp>::__value,
              static_cast<__leaf<__i, _Tp> &>(__other).__value),
         ...);
    }
};

template <class... _Tp>
class tuple : __leaves<index_sequence_for<_Tp...>, _Tp...>
{
    using _Base = __leaves<index_sequence_for<_Tp...>, _Tp...>;
    static constexpr size_t __size = sizeof...(_Tp);

    // [tuple.cnstr]: whether tuple(U &&...) is meant, and not a copy or a constructor with an allocator
    template <class _U0> static constexpr bool __is_value()
    {
        if constexpr (__size == 1)
            return !__is_same(__remove_cvref(_U0), tuple);
        else if constexpr (__size <= 3)
            return !__is_same(__remove_cvref(_U0), allocator_arg_t) ||
                   __is_same(__remove_cvref(__type_pack_element<0, _Tp...>),
                             allocator_arg_t);
        else
            return true;
    }
    // ... and whether tuple(tuple<U...>) goes by elements: a tuple of one may be made from the other tuple itself
    template <class _Other, class... _Up>
    static constexpr bool __is_by_element()
    {
        if constexpr (__size == 1)
            return ((!__is_convertible(_Other, _Tp) &&
                     !__is_constructible(_Tp, _Other) &&
                     !__is_same(_Tp, _Up)) &&
                    ...);
        else
            return true;
    }

  public:
    // (the library's own way to an element)
    template <size_t __i>
    constexpr __type_pack_element<__i, _Tp...> &__at() noexcept
    {
        return static_cast<__leaf<__i, __type_pack_element<__i, _Tp...>> &>(
                   *this)
            .__value;
    }
    template <size_t __i>
    constexpr const __type_pack_element<__i, _Tp...> &__at() const noexcept
    {
        return static_cast<
                   const __leaf<__i, __type_pack_element<__i, _Tp...>> &>(*this)
            .__value;
    }

    tuple(const tuple &) = default;
    tuple(tuple &&) = default;

    // In each of these the number of elements is a condition of its own in front: where it does not hold, nothing
    // behind it is looked at
    template <
        size_t __n = __size,
        enable_if_t<__n == __size && (__is_constructible(_Tp) && ...), int> = 0>
    constexpr explicit(!(__implicit_default<_Tp> && ...))
        tuple() noexcept((__is_nothrow_constructible(_Tp) && ...))
        : _Base()
    {
    }
    template <size_t __n = __size, enable_if_t<__n != 0, int> = 0,
              enable_if_t<__n == __size &&
                              (__is_constructible(_Tp, const _Tp &) && ...),
                          int> = 0>
    constexpr explicit(!(__is_convertible(const _Tp &, _Tp) && ...))
        tuple(const _Tp &...__t) noexcept(
            (__is_nothrow_constructible(_Tp, const _Tp &) && ...))
        : _Base(__each{}, __t...)
    {
    }
    template <class... _Up,
              enable_if_t<sizeof...(_Up) == __size && __size != 0, int> = 0,
              enable_if_t<
                  tuple::template __is_value<__type_pack_element<0, _Up...>>(),
                  int> = 0,
              enable_if_t<(__is_constructible(_Tp, _Up &&) && ...), int> = 0>
    constexpr explicit(!(__is_convertible(_Up &&, _Tp) && ...))
        tuple(_Up &&...__u) noexcept((__is_nothrow_constructible(_Tp, _Up &&) &&
                                      ...))
        : _Base(__each{}, static_cast<_Up &&>(__u)...)
    {
    }
    template <
        class... _Up,
        enable_if_t<sizeof...(_Up) == __size && __size != 0, int> = 0,
        enable_if_t<(__is_constructible(_Tp, const _Up &) && ...), int> = 0,
        enable_if_t<
            tuple::template __is_by_element<const tuple<_Up...> &, _Up...>(),
            int> = 0>
    constexpr explicit(!(__is_convertible(const _Up &, _Tp) && ...))
        tuple(const tuple<_Up...> &__other)
        : _Base(__as<const _Up &...>{}, __other)
    {
    }
    template <
        class... _Up,
        enable_if_t<sizeof...(_Up) == __size && __size != 0, int> = 0,
        enable_if_t<(__is_constructible(_Tp, _Up &&) && ...), int> = 0,
        enable_if_t<tuple::template __is_by_element<tuple<_Up...>, _Up...>(),
                    int> = 0>
    constexpr explicit(!(__is_convertible(_Up &&, _Tp) && ...))
        tuple(tuple<_Up...> &&__other)
        : _Base(__as<_Up &&...>{}, __other)
    {
    }
    template <class _U1, class _U2, size_t __n = __size,
              enable_if_t<__n == 2, int> = 0,
              enable_if_t<__is_constructible(tuple, const _U1 &, const _U2 &),
                          int> = 0>
    constexpr explicit(!__is_convertible(tuple<const _U1 &, const _U2 &>,
                                         tuple))
        tuple(const pair<_U1, _U2> &__p)
        : _Base(__each{}, __p.first, __p.second)
    {
    }
    template <class _U1, class _U2, size_t __n = __size,
              enable_if_t<__n == 2, int> = 0,
              enable_if_t<__is_constructible(tuple, _U1 &&, _U2 &&), int> = 0>
    constexpr explicit(!__is_convertible(tuple<_U1 &&, _U2 &&>, tuple))
        tuple(pair<_U1, _U2> &&__p)
        : _Base(__each{}, static_cast<_U1 &&>(__p.first),
                static_cast<_U2 &&>(__p.second))
    {
    }

    // [tuple.assign]: as pair's
    constexpr tuple &operator=(
        conditional_t<
            (__is_assignable(__add_lvalue_reference(_Tp), const _Tp &) && ...),
            tuple, __nothing> const &__t)
    {
        this->__assign(__as<const _Tp &...>{}, __t);
        return *this;
    }
    constexpr tuple &operator=(
        conditional_t<(__is_assignable(__add_lvalue_reference(_Tp), _Tp &&) &&
                       ...),
                      tuple, __nothing>
            &&__t) noexcept((__is_nothrow_assignable(_Tp &, _Tp &&) && ...))
    {
        this->__assign(__as<_Tp &&...>{}, __t);
        return *this;
    }
    template <
        class... _Up, enable_if_t<sizeof...(_Up) == __size, int> = 0,
        enable_if_t<(__is_assignable(_Tp &, const _Up &) && ...), int> = 0>
    constexpr tuple &operator=(const tuple<_Up...> &__t)
    {
        this->__assign(__as<const _Up &...>{}, __t);
        return *this;
    }
    template <class... _Up, enable_if_t<sizeof...(_Up) == __size, int> = 0,
              enable_if_t<(__is_assignable(_Tp &, _Up &&) && ...), int> = 0>
    constexpr tuple &operator=(tuple<_Up...> &&__t)
    {
        this->__assign(__as<_Up &&...>{}, __t);
        return *this;
    }
    template <
        class _U1, class _U2, size_t __n = __size,
        enable_if_t<__n == 2, int> = 0,
        enable_if_t<__is_assignable(tuple &, tuple<const _U1 &, const _U2 &>),
                    int> = 0>
    constexpr tuple &operator=(const pair<_U1, _U2> &__p)
    {
        __at<0>() = __p.first;
        __at<1>() = __p.second;
        return *this;
    }
    template <
        class _U1, class _U2, size_t __n = __size,
        enable_if_t<__n == 2, int> = 0,
        enable_if_t<__is_assignable(tuple &, tuple<_U1 &&, _U2 &&>), int> = 0>
    constexpr tuple &operator=(pair<_U1, _U2> &&__p)
    {
        __at<0>() = static_cast<_U1 &&>(__p.first);
        __at<1>() = static_cast<_U2 &&>(__p.second);
        return *this;
    }

    constexpr void swap(tuple &__t) noexcept((is_nothrow_swappable_v<_Tp> &&
                                              ...))
    {
        this->__swap_with(__t);
    }
};

template <class... _Up> tuple(_Up...) -> tuple<_Up...>;
template <class _T1, class _T2> tuple(pair<_T1, _T2>) -> tuple<_T1, _T2>;

template <class... _Tp>
constexpr enable_if_t<(is_swappable_v<_Tp> && ...)>
swap(tuple<_Tp...> &__x, tuple<_Tp...> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}

// [tuple.helper], [tuple.elem]
template <class... _Tp>
struct tuple_size<tuple<_Tp...>> : integral_constant<size_t, sizeof...(_Tp)> {};
template <size_t __i, class... _Tp> struct tuple_element<__i, tuple<_Tp...>> {
    static_assert(__i < sizeof...(_Tp),
                  "the tuple has no such element [tuple.helper]/1");
    using type = __type_pack_element<__i, _Tp...>;
};
template <size_t __i, class... _Tp>
constexpr __type_pack_element<__i, _Tp...> &get(tuple<_Tp...> &__t) noexcept
{
    return __t.template __at<__i>();
}
template <size_t __i, class... _Tp>
constexpr const __type_pack_element<__i, _Tp...> &
get(const tuple<_Tp...> &__t) noexcept
{
    return __t.template __at<__i>();
}
template <size_t __i, class... _Tp>
constexpr __type_pack_element<__i, _Tp...> &&get(tuple<_Tp...> &&__t) noexcept
{
    return static_cast<__type_pack_element<__i, _Tp...> &&>(
        __t.template __at<__i>());
}
template <size_t __i, class... _Tp>
constexpr const __type_pack_element<__i, _Tp...> &&
get(const tuple<_Tp...> &&__t) noexcept
{
    return static_cast<const __type_pack_element<__i, _Tp...> &&>(
        __t.template __at<__i>());
}

// the place of a type that is in the list once
template <class _Tp, class... _Up> constexpr size_t __place_of()
{
    size_t __place = 0, __i = 0, __count = 0;
    ((__is_same(_Tp, _Up) ? static_cast<void>((__place = __i++, ++__count))
                          : static_cast<void>(++__i)),
     ...);
    return __count == 1 ? __place : sizeof...(_Up);
}
template <class _Tp, class... _Up>
inline constexpr size_t __place = __v1::__place_of<_Tp, _Up...>();
template <class _Tp, class... _Up>
constexpr _Tp &get(tuple<_Up...> &__t) noexcept
{
    static_assert(__place<_Tp, _Up...> < sizeof...(_Up),
                  "the type is in the tuple exactly once [tuple.elem]/5");
    return __t.template __at<__place<_Tp, _Up...>>();
}
template <class _Tp, class... _Up>
constexpr const _Tp &get(const tuple<_Up...> &__t) noexcept
{
    static_assert(__place<_Tp, _Up...> < sizeof...(_Up),
                  "the type is in the tuple exactly once [tuple.elem]/5");
    return __t.template __at<__place<_Tp, _Up...>>();
}
template <class _Tp, class... _Up>
constexpr _Tp &&get(tuple<_Up...> &&__t) noexcept
{
    return static_cast<_Tp &&>(__v1::get<_Tp>(__t));
}
template <class _Tp, class... _Up>
constexpr const _Tp &&get(const tuple<_Up...> &&__t) noexcept
{
    return static_cast<const _Tp &&>(__v1::get<_Tp>(__t));
}

// [tuple.creation]
struct __ignore {
    template <class _Tp>
    constexpr const __ignore &operator=(const _Tp &) const noexcept
    {
        return *this;
    }
};
inline constexpr __ignore ignore{};
template <class... _Tp>
constexpr tuple<__unwrap_decay<_Tp>...> make_tuple(_Tp &&...__t)
{
    return tuple<__unwrap_decay<_Tp>...>(static_cast<_Tp &&>(__t)...);
}
template <class... _Tp>
constexpr tuple<_Tp &&...> forward_as_tuple(_Tp &&...__t) noexcept
{
    return tuple<_Tp &&...>(static_cast<_Tp &&>(__t)...);
}
template <class... _Tp> constexpr tuple<_Tp &...> tie(_Tp &...__t) noexcept
{
    return tuple<_Tp &...>(__t...);
}

// tuple_cat: each element of the result is element `inner` of tuple `outer`, both read off one table
template <size_t __n> struct __cat_table {
    size_t __outer[__n + 1] = {}, __inner[__n + 1] = {};
};
template <size_t... __sizes> constexpr auto __cat_places()
{
    __cat_table<(__sizes + ... + 0)> __table;
    size_t __at = 0, __outer = 0;
    auto __row = [&](size_t __size) {
        for (size_t __i = 0; __i != __size; ++__i, ++__at) {
            __table.__outer[__at] = __outer;
            __table.__inner[__at] = __i;
        }
        ++__outer;
    };
    (__row(__sizes), ...);
    return __table;
}
template <class... _Tuples> struct __cat {
    static constexpr auto __places =
        __v1::__cat_places<tuple_size<__remove_cvref(_Tuples)>::value...>();
    template <size_t __k>
    using __element = tuple_element_t<
        __places.__inner[__k],
        __remove_cvref(__type_pack_element<__places.__outer[__k], _Tuples...>)>;
    template <size_t... __k>
    static constexpr tuple<__element<__k>...>
    __make([[maybe_unused]] tuple<_Tuples &&...> __all, index_sequence<__k...>)
    {
        return tuple<__element<__k>...>(get<__places.__inner[__k]>(
            static_cast<
                __type_pack_element<__places.__outer[__k], _Tuples...> &&>(
                __all.template __at<__places.__outer[__k]>()))...);
    }
};
template <class... _Tuples> constexpr auto tuple_cat(_Tuples &&...__t)
{
    return __cat<_Tuples...>::__make(
        tuple<_Tuples &&...>(static_cast<_Tuples &&>(__t)...),
        make_index_sequence<(tuple_size<__remove_cvref(_Tuples)>::value + ... +
                             0)>{});
}

// [tuple.apply]
template <class _Fn, class _Tuple, size_t... __i>
constexpr decltype(auto)
__apply(_Fn &&__f, _Tuple &&__t, index_sequence<__i...>) noexcept(
    noexcept(__builtin_invoke(static_cast<_Fn &&>(__f),
                              get<__i>(static_cast<_Tuple &&>(__t))...)))
{
    return __builtin_invoke(static_cast<_Fn &&>(__f),
                            get<__i>(static_cast<_Tuple &&>(__t))...);
}
template <class _Fn, class _Tuple>
constexpr decltype(auto)
apply(_Fn &&__f, _Tuple &&__t) noexcept(noexcept(__v1::__apply(
    static_cast<_Fn &&>(__f), static_cast<_Tuple &&>(__t),
    make_index_sequence<tuple_size<__remove_reference_t(_Tuple)>::value>{})))
{
    return __v1::__apply(
        static_cast<_Fn &&>(__f), static_cast<_Tuple &&>(__t),
        make_index_sequence<tuple_size<__remove_reference_t(_Tuple)>::value>{});
}
template <class _Tp, class _Tuple, size_t... __i>
constexpr _Tp __make_from(_Tuple &&__t, index_sequence<__i...>)
{
    return _Tp(get<__i>(static_cast<_Tuple &&>(__t))...);
}
template <class _Tp, class _Tuple> constexpr _Tp make_from_tuple(_Tuple &&__t)
{
    return __v1::__make_from<_Tp>(
        static_cast<_Tuple &&>(__t),
        make_index_sequence<tuple_size<__remove_reference_t(_Tuple)>::value>{});
}

// [tuple.rel]
template <class... _Tp, class... _Up, size_t... __i>
constexpr bool __equal(const tuple<_Tp...> &__x, const tuple<_Up...> &__y,
                       index_sequence<__i...>)
{
    return (bool(__x.template __at<__i>() == __y.template __at<__i>()) && ...);
}
template <class... _Tp, class... _Up>
constexpr bool operator==(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    static_assert(sizeof...(_Tp) == sizeof...(_Up),
                  "tuples of different sizes are not compared [tuple.rel]/1");
    return __v1::__equal(__x, __y, index_sequence_for<_Tp...>{});
}
#if __cplusplus >= 202002L
template <class _Result, class... _Tp, class... _Up, size_t... __i>
constexpr _Result __compare(const tuple<_Tp...> &__x, const tuple<_Up...> &__y,
                            index_sequence<__i...>)
{
    _Result __c = strong_ordering::equal;
    static_cast<void>(
        (((__c = __v1::__synth_three_way(__x.template __at<__i>(),
                                         __y.template __at<__i>())) == 0) &&
         ...));
    return __c;
}
template <class... _Tp, class... _Up,
          enable_if_t<sizeof...(_Tp) == sizeof...(_Up), int> = 0>
constexpr common_comparison_category_t<__synth_result<_Tp, _Up>...>
operator<=>(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    return __v1::__compare<
        common_comparison_category_t<__synth_result<_Tp, _Up>...>>(
        __x, __y, index_sequence_for<_Tp...>{});
}
#else
template <class... _Tp, class... _Up>
constexpr bool operator!=(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    return !(__x == __y);
}
// (the first element that differs decides: 1 before, -1 behind, 0 none yet)
template <class... _Tp, class... _Up, size_t... __i>
constexpr bool __less(const tuple<_Tp...> &__x, const tuple<_Up...> &__y,
                      index_sequence<__i...>)
{
    int __order = 0;
    static_cast<void>((
        (__order = __x.template __at<__i>() < __y.template __at<__i>()   ? 1
                   : __y.template __at<__i>() < __x.template __at<__i>() ? -1
                                                                         : 0) ||
        ...));
    return __order == 1;
}
template <class... _Tp, class... _Up>
constexpr bool operator<(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    static_assert(sizeof...(_Tp) == sizeof...(_Up),
                  "tuples of different sizes are not compared [tuple.rel]");
    return __v1::__less(__x, __y, index_sequence_for<_Tp...>{});
}
template <class... _Tp, class... _Up>
constexpr bool operator>(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    return __y < __x;
}
template <class... _Tp, class... _Up>
constexpr bool operator<=(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    return !(__y < __x);
}
template <class... _Tp, class... _Up>
constexpr bool operator>=(const tuple<_Tp...> &__x, const tuple<_Up...> &__y)
{
    return !(__x < __y);
}
#endif

// [pairs.pair]: the piecewise constructor
template <class _T1, class _T2>
template <class _Tuple1, class _Tuple2, size_t... __i, size_t... __j>
constexpr pair<_T1, _T2>::pair([[maybe_unused]] _Tuple1 &__a1,
                               [[maybe_unused]] _Tuple2 &__a2,
                               index_sequence<__i...>, index_sequence<__j...>)
    : first(static_cast<tuple_element_t<__i, _Tuple1> &&>(
          __a1.template __at<__i>())...),
      second(static_cast<tuple_element_t<__j, _Tuple2> &&>(
          __a2.template __at<__j>())...)
{
}

} // namespace __v1
} // namespace std
