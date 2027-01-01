// What of <compare> [compare.syn] needs no concept.  The compiler makes values of the three classes for a built-in <=>.
#pragma once
#if __cplusplus >= 202002L
#include <__v/traits.h>

namespace std
{
inline namespace __v1
{

// [cmp.categories.pre]/3: what a literal 0 converts to, and nothing else
struct __zero {
    consteval __zero(int __z) noexcept
    {
        if (__z != 0)
            __builtin_unreachable();
    }
};

class partial_ordering
{
    signed char __value;
    friend class weak_ordering;
    friend class strong_ordering;
    constexpr explicit partial_ordering(signed char __v) noexcept : __value(__v)
    {
    }

  public:
    static const partial_ordering less, equivalent, greater, unordered;
    friend constexpr bool operator==(partial_ordering,
                                     partial_ordering) = default;
    friend constexpr bool operator==(partial_ordering __v, __zero) noexcept
    {
        return __v.__value == 0;
    }
    friend constexpr bool operator<(partial_ordering __v, __zero) noexcept
    {
        return __v.__value == -1;
    }
    friend constexpr bool operator>(partial_ordering __v, __zero) noexcept
    {
        return __v.__value == 1;
    }
    friend constexpr bool operator<=(partial_ordering __v, __zero) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr bool operator>=(partial_ordering __v, __zero) noexcept
    {
        return (__v.__value & 1) == __v.__value;
    }
    friend constexpr bool operator<(__zero, partial_ordering __v) noexcept
    {
        return __v.__value == 1;
    }
    friend constexpr bool operator>(__zero, partial_ordering __v) noexcept
    {
        return __v.__value == -1;
    }
    friend constexpr bool operator<=(__zero, partial_ordering __v) noexcept
    {
        return (__v.__value & 1) == __v.__value;
    }
    friend constexpr bool operator>=(__zero, partial_ordering __v) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr partial_ordering operator<=>(partial_ordering __v,
                                                  __zero) noexcept
    {
        return __v;
    }
    friend constexpr partial_ordering operator<=>(__zero,
                                                  partial_ordering __v) noexcept
    {
        return partial_ordering(__v.__value == 2
                                    ? __v.__value
                                    : static_cast<signed char>(-__v.__value));
    }
};
inline constexpr partial_ordering partial_ordering::less(-1);
inline constexpr partial_ordering partial_ordering::equivalent(0);
inline constexpr partial_ordering partial_ordering::greater(1);
inline constexpr partial_ordering partial_ordering::unordered(2);

class weak_ordering
{
    signed char __value;
    friend class strong_ordering;
    constexpr explicit weak_ordering(signed char __v) noexcept : __value(__v)
    {
    }

  public:
    static const weak_ordering less, equivalent, greater;
    constexpr operator partial_ordering() const noexcept
    {
        return partial_ordering(__value);
    }
    friend constexpr bool operator==(weak_ordering, weak_ordering) = default;
    friend constexpr bool operator==(weak_ordering __v, __zero) noexcept
    {
        return __v.__value == 0;
    }
    friend constexpr bool operator<(weak_ordering __v, __zero) noexcept
    {
        return __v.__value < 0;
    }
    friend constexpr bool operator>(weak_ordering __v, __zero) noexcept
    {
        return __v.__value > 0;
    }
    friend constexpr bool operator<=(weak_ordering __v, __zero) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr bool operator>=(weak_ordering __v, __zero) noexcept
    {
        return __v.__value >= 0;
    }
    friend constexpr bool operator<(__zero, weak_ordering __v) noexcept
    {
        return __v.__value > 0;
    }
    friend constexpr bool operator>(__zero, weak_ordering __v) noexcept
    {
        return __v.__value < 0;
    }
    friend constexpr bool operator<=(__zero, weak_ordering __v) noexcept
    {
        return __v.__value >= 0;
    }
    friend constexpr bool operator>=(__zero, weak_ordering __v) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr weak_ordering operator<=>(weak_ordering __v,
                                               __zero) noexcept
    {
        return __v;
    }
    friend constexpr weak_ordering operator<=>(__zero,
                                               weak_ordering __v) noexcept
    {
        return weak_ordering(static_cast<signed char>(-__v.__value));
    }
};
inline constexpr weak_ordering weak_ordering::less(-1);
inline constexpr weak_ordering weak_ordering::equivalent(0);
inline constexpr weak_ordering weak_ordering::greater(1);

class strong_ordering
{
    signed char __value;
    constexpr explicit strong_ordering(signed char __v) noexcept : __value(__v)
    {
    }

  public:
    static const strong_ordering less, equal, equivalent, greater;
    constexpr operator partial_ordering() const noexcept
    {
        return partial_ordering(__value);
    }
    constexpr operator weak_ordering() const noexcept
    {
        return weak_ordering(__value);
    }
    friend constexpr bool operator==(strong_ordering,
                                     strong_ordering) = default;
    friend constexpr bool operator==(strong_ordering __v, __zero) noexcept
    {
        return __v.__value == 0;
    }
    friend constexpr bool operator<(strong_ordering __v, __zero) noexcept
    {
        return __v.__value < 0;
    }
    friend constexpr bool operator>(strong_ordering __v, __zero) noexcept
    {
        return __v.__value > 0;
    }
    friend constexpr bool operator<=(strong_ordering __v, __zero) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr bool operator>=(strong_ordering __v, __zero) noexcept
    {
        return __v.__value >= 0;
    }
    friend constexpr bool operator<(__zero, strong_ordering __v) noexcept
    {
        return __v.__value > 0;
    }
    friend constexpr bool operator>(__zero, strong_ordering __v) noexcept
    {
        return __v.__value < 0;
    }
    friend constexpr bool operator<=(__zero, strong_ordering __v) noexcept
    {
        return __v.__value >= 0;
    }
    friend constexpr bool operator>=(__zero, strong_ordering __v) noexcept
    {
        return __v.__value <= 0;
    }
    friend constexpr strong_ordering operator<=>(strong_ordering __v,
                                                 __zero) noexcept
    {
        return __v;
    }
    friend constexpr strong_ordering operator<=>(__zero,
                                                 strong_ordering __v) noexcept
    {
        return strong_ordering(static_cast<signed char>(-__v.__value));
    }
};
inline constexpr strong_ordering strong_ordering::less(-1);
inline constexpr strong_ordering strong_ordering::equal(0);
inline constexpr strong_ordering strong_ordering::equivalent(0);
inline constexpr strong_ordering strong_ordering::greater(1);

constexpr bool is_eq(partial_ordering __c) noexcept
{
    return __c == 0;
}
constexpr bool is_neq(partial_ordering __c) noexcept
{
    return __c != 0;
}
constexpr bool is_lt(partial_ordering __c) noexcept
{
    return __c < 0;
}
constexpr bool is_lteq(partial_ordering __c) noexcept
{
    return __c <= 0;
}
constexpr bool is_gt(partial_ordering __c) noexcept
{
    return __c > 0;
}
constexpr bool is_gteq(partial_ordering __c) noexcept
{
    return __c >= 0;
}

// [cmp.common]: the weakest of them, void when one is no category
template <class _Tp>
inline constexpr int __category_rank = __is_same(_Tp, strong_ordering)    ? 0
                                       : __is_same(_Tp, weak_ordering)    ? 1
                                       : __is_same(_Tp, partial_ordering) ? 2
                                                                          : 3;
constexpr int __weakest(int __r)
{
    return __r;
}
template <class... _Int>
constexpr int __weakest(int __a, int __b, _Int... __rest)
{
    return __v1::__weakest(__a > __b ? __a : __b, __rest...);
}
template <class... _Tp>
using common_comparison_category_t =
    __type_pack_element<__v1::__weakest(0, __category_rank<_Tp>...),
                        strong_ordering, weak_ordering, partial_ordering, void>;
template <class... _Tp> struct common_comparison_category {
    using type = common_comparison_category_t<_Tp...>;
};

template <class _Tp, class _Up = _Tp>
using compare_three_way_result_t =
    decltype(declval<const __remove_reference_t(_Tp) &>() <=>
             declval<const __remove_reference_t(_Up) &>());
template <class _Tp, class _Up, class = void> struct __three_way_result {};
template <class _Tp, class _Up>
struct __three_way_result<_Tp, _Up,
                          void_t<compare_three_way_result_t<_Tp, _Up>>> {
    using type = compare_three_way_result_t<_Tp, _Up>;
};
template <class _Tp, class _Up = _Tp>
struct compare_three_way_result : __three_way_result<_Tp, _Up> {};

// [comparisons.three.way]
struct compare_three_way {
    using is_transparent = void;
    template <class _Tp, class _Up>
    constexpr auto operator()(_Tp &&__t, _Up &&__u) const
        noexcept(noexcept(static_cast<_Tp &&>(__t) <=>
                          static_cast<_Up &&>(__u)))
            -> decltype(static_cast<_Tp &&>(__t) <=> static_cast<_Up &&>(__u))
    {
        return static_cast<_Tp &&>(__t) <=> static_cast<_Up &&>(__u);
    }
};

constexpr bool __as_bool(bool __b) noexcept
{
    return __b;
}
// [expos.only.entity]: synth-three-way
template <class _Tp, class _Up>
    requires requires(const _Tp &__t, const _Up &__u) {
        __v1::__as_bool(__t < __u);
        __v1::__as_bool(__u < __t);
    }
constexpr auto __synth_three_way(const _Tp &__t, const _Up &__u)
{
    if constexpr (requires {
                      requires __category_rank<decltype(__t <=> __u)> < 3;
                  })
        return __t <=> __u;
    else
        return __t < __u   ? weak_ordering::less
               : __u < __t ? weak_ordering::greater
                           : weak_ordering::equivalent;
}
template <class _Tp, class _Up = _Tp>
using __synth_result =
    decltype(__v1::__synth_three_way(declval<_Tp &>(), declval<_Up &>()));

} // namespace __v1
} // namespace std
#endif
