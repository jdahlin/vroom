// The concepts [concepts.syn], each from the compiler's answer where it has one.
#pragma once
#if __cplusplus >= 202002L // (and empty before)
#include <__v/utility.h>

namespace std
{
inline namespace __v1
{

// [concepts.lang]
template <class _Tp, class _Up>
concept __same_as = __is_same(_Tp, _Up);
template <class _Tp, class _Up>
concept same_as = __same_as<_Tp, _Up> && __same_as<_Up, _Tp>;
template <class _Derived, class _Base>
concept derived_from =
    __is_base_of(_Base, _Derived) &&
    __is_convertible(const volatile _Derived *, const volatile _Base *);
template <class _From, class _To>
concept convertible_to = __is_convertible(_From, _To) &&
                         requires { static_cast<_To>(declval<_From>()); };
template <class _Tp, class _Up>
concept common_reference_with =
    same_as<common_reference_t<_Tp, _Up>, common_reference_t<_Up, _Tp>> &&
    convertible_to<_Tp, common_reference_t<_Tp, _Up>> &&
    convertible_to<_Up, common_reference_t<_Tp, _Up>>;
template <class _Tp, class _Up>
concept common_with =
    same_as<common_type_t<_Tp, _Up>, common_type_t<_Up, _Tp>> &&
    requires {
        static_cast<common_type_t<_Tp, _Up>>(declval<_Tp>());
        static_cast<common_type_t<_Tp, _Up>>(declval<_Up>());
    } &&
    common_reference_with<__add_lvalue_reference(const _Tp),
                          __add_lvalue_reference(const _Up)> &&
    common_reference_with<
        __add_lvalue_reference(common_type_t<_Tp, _Up>),
        common_reference_t<__add_lvalue_reference(const _Tp),
                           __add_lvalue_reference(const _Up)>>;

// [concepts.arithmetic]
template <class _Tp>
concept integral = __is_integral(_Tp);
template <class _Tp>
concept signed_integral = integral<_Tp> && __is_signed(_Tp);
template <class _Tp>
concept unsigned_integral = integral<_Tp> && !signed_integral<_Tp>;
template <class _Tp>
concept floating_point = __is_floating_point(_Tp);

template <class _Lhs, class _Rhs>
concept assignable_from =
    __is_lvalue_reference(_Lhs) &&
    common_reference_with<const __remove_reference_t(_Lhs) &,
                          const __remove_reference_t(_Rhs) &> &&
    requires(_Lhs __l, _Rhs &&__r) {
        { __l = static_cast<_Rhs &&>(__r) } -> same_as<_Lhs>;
    };

// [concept.destructible] to [concept.copyconstructible]
template <class _Tp>
concept destructible = __is_nothrow_destructible(_Tp);
template <class _Tp, class... _Args>
concept constructible_from =
    destructible<_Tp> && __is_constructible(_Tp, _Args...);
template <class _Tp>
concept default_initializable = constructible_from<_Tp> && requires {
    _Tp{};
    ::new _Tp;
};
template <class _Tp>
concept move_constructible =
    constructible_from<_Tp, _Tp> && convertible_to<_Tp, _Tp>;
template <class _Tp>
concept copy_constructible =
    move_constructible<_Tp> && constructible_from<_Tp, _Tp &> &&
    convertible_to<_Tp &, _Tp> && constructible_from<_Tp, const _Tp &> &&
    convertible_to<const _Tp &, _Tp> && constructible_from<_Tp, const _Tp> &&
    convertible_to<const _Tp, _Tp>;

// [concept.swappable]
template <class _Tp>
concept __named = __is_class(__remove_reference_t(_Tp)) ||
                  __is_union(__remove_reference_t(_Tp)) ||
                  __is_enum(__remove_reference_t(_Tp));
namespace __ranges_swap
{
template <class _Tp> void swap(_Tp &, _Tp &) = delete;
template <class _Tp, class _Up>
concept __by_lookup =
    (__named<_Tp> || __named<_Up>) && requires(_Tp &&__t, _Up &&__u) {
        swap(static_cast<_Tp &&>(__t), static_cast<_Up &&>(__u));
    };
struct __swap {
    template <class _Tp, class _Up>
        requires __by_lookup<_Tp, _Up>
    constexpr void operator()(_Tp &&__t, _Up &&__u) const
        noexcept(noexcept(swap(static_cast<_Tp &&>(__t),
                               static_cast<_Up &&>(__u))))
    {
        swap(static_cast<_Tp &&>(__t), static_cast<_Up &&>(__u));
    }
    template <class _Tp, class _Up, size_t __n>
        requires(!__by_lookup<_Tp (&)[__n], _Up (&)[__n]>) &&
                requires(const __swap &__s, _Tp &__t, _Up &__u) {
                    __s(__t, __u);
                }
    constexpr void operator()(_Tp (&__t)[__n], _Up (&__u)[__n]) const
        noexcept(noexcept(declval<const __swap &>()(*__t, *__u)))
    {
        for (size_t __k = 0; __k != __n; ++__k)
            (*this)(__t[__k], __u[__k]);
    }
    template <class _Tp>
        requires(!__by_lookup<_Tp &, _Tp &>) && move_constructible<_Tp> &&
                assignable_from<_Tp &, _Tp>
    constexpr void operator()(_Tp &__x, _Tp &__y) const
        noexcept(__is_nothrow_constructible(_Tp, _Tp &&) &&
                 __is_nothrow_assignable(_Tp &, _Tp &&))
    {
        _Tp __z(static_cast<_Tp &&>(__x));
        __x = static_cast<_Tp &&>(__y);
        __y = static_cast<_Tp &&>(__z);
    }
};
} // namespace __ranges_swap
namespace ranges
{
inline namespace __objects
{
inline constexpr __ranges_swap::__swap swap{};
}
} // namespace ranges
template <class _Tp>
concept swappable = requires(_Tp &__a, _Tp &__b) { ranges::swap(__a, __b); };
template <class _Tp, class _Up>
concept swappable_with =
    common_reference_with<_Tp, _Up> && requires(_Tp &&__t, _Up &&__u) {
        ranges::swap(static_cast<_Tp &&>(__t), static_cast<_Tp &&>(__t));
        ranges::swap(static_cast<_Up &&>(__u), static_cast<_Up &&>(__u));
        ranges::swap(static_cast<_Tp &&>(__t), static_cast<_Up &&>(__u));
        ranges::swap(static_cast<_Up &&>(__u), static_cast<_Tp &&>(__t));
    };

// [concepts.compare]
template <class _Tp>
concept __truth = convertible_to<_Tp, bool> && requires(_Tp &&__b) {
    { !static_cast<_Tp &&>(__b) } -> convertible_to<bool>;
};
template <class _Tp, class _Up>
concept __equals = requires(const __remove_reference_t(_Tp) &__t,
                            const __remove_reference_t(_Up) &__u) {
    { __t == __u } -> __truth;
    { __t != __u } -> __truth;
    { __u == __t } -> __truth;
    { __u != __t } -> __truth;
};
template <class _Tp, class _Up>
concept __ordered_with = requires(const __remove_reference_t(_Tp) &__t,
                                  const __remove_reference_t(_Up) &__u) {
    { __t < __u } -> __truth;
    { __t > __u } -> __truth;
    { __t <= __u } -> __truth;
    { __t >= __u } -> __truth;
    { __u < __t } -> __truth;
    { __u > __t } -> __truth;
    { __u <= __t } -> __truth;
    { __u >= __t } -> __truth;
};
template <class _Tp>
concept equality_comparable = requires(const __remove_reference_t(_Tp) &__a,
                                       const __remove_reference_t(_Tp) &__b) {
    { __a == __b } -> __truth;
    { __a != __b } -> __truth;
};
template <class _Tp, class _Up>
using __both_as = common_reference_t<const __remove_reference_t(_Tp) &,
                                     const __remove_reference_t(_Up) &>;
template <class _Tp, class _Up>
concept equality_comparable_with =
    equality_comparable<_Tp> && equality_comparable<_Up> &&
    common_reference_with<const __remove_reference_t(_Tp) &,
                          const __remove_reference_t(_Up) &> &&
    equality_comparable<__both_as<_Tp, _Up>> && __equals<_Tp, _Up>;
template <class _Tp>
concept totally_ordered =
    equality_comparable<_Tp> && requires(const __remove_reference_t(_Tp) &__a,
                                         const __remove_reference_t(_Tp) &__b) {
        { __a < __b } -> __truth;
        { __a > __b } -> __truth;
        { __a <= __b } -> __truth;
        { __a >= __b } -> __truth;
    };
template <class _Tp, class _Up>
concept totally_ordered_with =
    totally_ordered<_Tp> && totally_ordered<_Up> &&
    equality_comparable_with<_Tp, _Up> &&
    totally_ordered<__both_as<_Tp, _Up>> && __ordered_with<_Tp, _Up>;

// [concepts.object]
template <class _Tp>
concept movable = __is_object(_Tp) && move_constructible<_Tp> &&
                  assignable_from<_Tp &, _Tp> && swappable<_Tp>;
template <class _Tp>
concept copyable =
    copy_constructible<_Tp> && movable<_Tp> && assignable_from<_Tp &, _Tp &> &&
    assignable_from<_Tp &, const _Tp &> && assignable_from<_Tp &, const _Tp>;
template <class _Tp>
concept semiregular = copyable<_Tp> && default_initializable<_Tp>;
template <class _Tp>
concept regular = semiregular<_Tp> && equality_comparable<_Tp>;

// [concepts.callable]
template <class _Fn, class... _Args>
concept invocable = is_invocable_v<_Fn, _Args...>;
template <class _Fn, class... _Args>
concept regular_invocable = invocable<_Fn, _Args...>;
template <class _Fn, class... _Args>
concept predicate =
    regular_invocable<_Fn, _Args...> && __truth<invoke_result_t<_Fn, _Args...>>;
template <class _Rel, class _Tp, class _Up>
concept relation = predicate<_Rel, _Tp, _Tp> && predicate<_Rel, _Up, _Up> &&
                   predicate<_Rel, _Tp, _Up> && predicate<_Rel, _Up, _Tp>;
template <class _Rel, class _Tp, class _Up>
concept equivalence_relation = relation<_Rel, _Tp, _Up>;
template <class _Rel, class _Tp, class _Up>
concept strict_weak_order = relation<_Rel, _Tp, _Up>;

// [cmp.concept]
template <class _Tp, class _Cat>
concept __compares_as = same_as<common_comparison_category_t<_Tp, _Cat>, _Cat>;
template <class _Tp, class _Cat = partial_ordering>
concept three_way_comparable = __equals<_Tp, _Tp> && __ordered_with<_Tp, _Tp> &&
                               requires(const __remove_reference_t(_Tp) &__a,
                                        const __remove_reference_t(_Tp) &__b) {
                                   { __a <=> __b } -> __compares_as<_Cat>;
                               };
template <class _Tp, class _Up, class _Cat = partial_ordering>
concept three_way_comparable_with =
    three_way_comparable<_Tp, _Cat> && three_way_comparable<_Up, _Cat> &&
    common_reference_with<const __remove_reference_t(_Tp) &,
                          const __remove_reference_t(_Up) &> &&
    three_way_comparable<__both_as<_Tp, _Up>, _Cat> && __equals<_Tp, _Up> &&
    __ordered_with<_Tp, _Up> &&
    requires(const __remove_reference_t(_Tp) &__t,
             const __remove_reference_t(_Up) &__u) {
        { __t <=> __u } -> __compares_as<_Cat>;
        { __u <=> __t } -> __compares_as<_Cat>;
    };

} // namespace __v1
} // namespace std
#endif
