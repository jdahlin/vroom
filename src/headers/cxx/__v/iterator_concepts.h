// C++20's half of <iterator>: the concepts [iterator.concepts], and the iterators and operations that are built on them.
#pragma once
#include <__v/concepts.h>
#include <__v/iterator.h>
#include <__v/operations.h>
#include <__v/range_compare.h>

namespace std
{
inline namespace __v1
{

// [incrementable.traits], [readable.traits]
template <class> struct incrementable_traits {};
template <class _Tp>
    requires __is_object
(_Tp) struct incrementable_traits<_Tp *> {
    using difference_type = ptrdiff_t;
};
template <class _It>
struct incrementable_traits<const _It> : incrementable_traits<_It> {};
template <class _Tp>
    requires requires { typename _Tp::difference_type; }
struct incrementable_traits<_Tp> {
    using difference_type = typename _Tp::difference_type;
};
template <class _Tp>
    requires(
        !requires { typename _Tp::difference_type; } &&
        requires(const _Tp &__a, const _Tp &__b) {
            { __a - __b } -> integral;
        })
struct incrementable_traits<_Tp> {
    using difference_type =
        __make_signed(decltype(declval<_Tp>() - declval<_Tp>()));
};

template <class _Tp> struct __value_if_object {};
template <class _Tp>
    requires __is_object
(_Tp) struct __value_if_object<_Tp> {
    using value_type = __remove_cv(_Tp);
};
template <class> struct indirectly_readable_traits {};
template <class _Tp>
struct indirectly_readable_traits<_Tp *> : __value_if_object<_Tp> {};
template <class _It>
    requires __is_array
(_It) struct indirectly_readable_traits<_It> {
    using value_type = __remove_cv(__remove_extent(_It));
};
template <class _It>
struct indirectly_readable_traits<const _It> : indirectly_readable_traits<_It> {
};
template <class _Tp>
concept __has_value_type = requires { typename _Tp::value_type; };
template <class _Tp>
concept __has_element_type = requires { typename _Tp::element_type; };
template <__has_value_type _Tp>
struct indirectly_readable_traits<_Tp>
    : __value_if_object<typename _Tp::value_type> {};
template <__has_element_type _Tp>
struct indirectly_readable_traits<_Tp>
    : __value_if_object<typename _Tp::element_type> {};
template <__has_value_type _Tp>
    requires __has_element_type<_Tp>
struct indirectly_readable_traits<_Tp> {};
template <__has_value_type _Tp>
    requires __has_element_type<_Tp> && __is_same
(__remove_cv(typename _Tp::element_type),
 __remove_cv(typename _Tp::value_type)) struct indirectly_readable_traits<_Tp>
    : __value_if_object<typename _Tp::value_type> {};

// (a specialization of iterator_traits goes before both)
template <class _It>
concept __traits_are_ours =
    requires { typename iterator_traits<_It>::__primary; };
template <class _It> struct __differences : iterator_traits<_It> {};
template <__traits_are_ours _It>
struct __differences<_It> : incrementable_traits<_It> {};
template <class _It> struct __values : iterator_traits<_It> {};
template <__traits_are_ours _It>
struct __values<_It> : indirectly_readable_traits<_It> {};
template <class _Tp>
using iter_difference_t =
    typename __differences<__remove_cvref(_Tp)>::difference_type;
template <class _Tp>
using iter_value_t = typename __values<__remove_cvref(_Tp)>::value_type;

template <class _Tp>
concept __referenceable = requires { typename __type_identity_t<_Tp &>; };
template <class _Tp>
concept __dereferenceable = requires(_Tp &__t) {
    { *__t } -> __referenceable;
};
template <__dereferenceable _Tp>
using iter_reference_t = decltype(*declval<_Tp &>());

// [iterator.cust.move]
namespace __ranges_move
{
void iter_move() = delete;
template <class _Tp>
concept __by_lookup = (__named<_Tp>) && requires(_Tp &&__t) {
    iter_move(static_cast<_Tp &&>(__t));
};
struct __iter_move {
    template <__by_lookup _Tp>
    constexpr decltype(auto) operator()(_Tp &&__t) const
        noexcept(noexcept(iter_move(static_cast<_Tp &&>(__t))))
    {
        return iter_move(static_cast<_Tp &&>(__t));
    }
    template <__dereferenceable _Tp>
        requires(!__by_lookup<_Tp>)
    constexpr decltype(auto) operator()(_Tp &&__t) const
        noexcept(noexcept(*static_cast<_Tp &&>(__t)))
    {
        using _Ref = decltype(*static_cast<_Tp &&>(__t));
        if constexpr (__is_lvalue_reference(_Ref))
            return static_cast<__remove_reference_t(_Ref) &&>(
                *static_cast<_Tp &&>(__t));
        else
            return *static_cast<_Tp &&>(__t);
    }
};
} // namespace __ranges_move
namespace ranges
{
inline namespace __objects
{
inline constexpr __ranges_move::__iter_move iter_move{};
}
} // namespace ranges
template <__dereferenceable _Tp>
    requires requires(_Tp &__t) {
        { ranges::iter_move(__t) } -> __referenceable;
    }
using iter_rvalue_reference_t = decltype(ranges::iter_move(declval<_Tp &>()));

// [iterator.concept.readable] to [iterator.concept.contiguous]
template <class _In>
concept __readable =
    requires(const _In __i) {
        typename iter_value_t<_In>;
        typename iter_reference_t<_In>;
        typename iter_rvalue_reference_t<_In>;
        { *__i } -> __same_as<iter_reference_t<_In>>;
        { ranges::iter_move(__i) } -> __same_as<iter_rvalue_reference_t<_In>>;
    } && common_reference_with<iter_reference_t<_In> &&, iter_value_t<_In> &> &&
    common_reference_with<iter_reference_t<_In> &&,
                          iter_rvalue_reference_t<_In> &&> &&
    common_reference_with<iter_rvalue_reference_t<_In> &&,
                          const iter_value_t<_In> &>;
template <class _In>
concept indirectly_readable = __readable<__remove_cvref(_In)>;
template <indirectly_readable _Tp>
using iter_common_reference_t =
    common_reference_t<iter_reference_t<_Tp>, iter_value_t<_Tp> &>;
template <class _Out, class _Tp>
concept indirectly_writable = requires(_Out &&__o, _Tp &&__t) {
    *__o = static_cast<_Tp &&>(__t);
    *static_cast<_Out &&>(__o) = static_cast<_Tp &&>(__t);
    const_cast<const iter_reference_t<_Out> &&>(*__o) =
        static_cast<_Tp &&>(__t);
    const_cast<const iter_reference_t<_Out> &&>(*static_cast<_Out &&>(__o)) =
        static_cast<_Tp &&>(__t);
};
template <class _Tp>
concept __signed_number =
    __is_integral(_Tp) && __is_signed(_Tp) && !__is_same(_Tp, bool);
template <class _It>
concept weakly_incrementable = movable<_It> && requires(_It __i) {
    typename iter_difference_t<_It>;
    requires __signed_number<iter_difference_t<_It>>;
    { ++__i } -> __same_as<_It &>;
    __i++;
};
template <class _It>
concept incrementable =
    regular<_It> && weakly_incrementable<_It> && requires(_It __i) {
        { __i++ } -> __same_as<_It>;
    };
template <class _It>
concept input_or_output_iterator =
    weakly_incrementable<_It> && requires(_It __i) {
        { *__i } -> __referenceable;
    };
template <class _Sp, class _It>
concept sentinel_for = semiregular<_Sp> && input_or_output_iterator<_It> &&
                       requires(const __remove_reference_t(_Sp) &__t,
                                const __remove_reference_t(_It) &__u) {
                           { __t == __u } -> __truth;
                           { __t != __u } -> __truth;
                           { __u == __t } -> __truth;
                           { __u != __t } -> __truth;
                       };
template <class _Sp, class _It>
inline constexpr bool disable_sized_sentinel_for = false;
template <class _Sp, class _It>
concept sized_sentinel_for =
    sentinel_for<_Sp, _It> &&
    !disable_sized_sentinel_for<__remove_cv(_Sp), __remove_cv(_It)> &&
    requires(const _It &__i, const _Sp &__s) {
        { __s - __i } -> __same_as<iter_difference_t<_It>>;
        { __i - __s } -> __same_as<iter_difference_t<_It>>;
    };

// (ITER_CONCEPT of the standard: what the iterator says of itself)
template <class _It> struct __concept_of {};
template <class _It>
    requires requires { typename iterator_traits<_It>::iterator_concept; }
struct __concept_of<_It> {
    using type = typename iterator_traits<_It>::iterator_concept;
};
template <__traits_are_ours _It> struct __concept_of<_It> {
    using type = random_access_iterator_tag;
};
template <__traits_are_ours _It>
    requires requires { typename _It::iterator_category; } &&
             (!requires { typename _It::iterator_concept; })
struct __concept_of<_It> {
    using type = typename _It::iterator_category;
};
template <__traits_are_ours _It>
    requires requires { typename _It::iterator_concept; }
struct __concept_of<_It> {
    using type = typename _It::iterator_concept;
};
template <class _It>
    requires(!__traits_are_ours<_It>) &&
            (!requires { typename iterator_traits<_It>::iterator_concept; }) &&
            requires { typename iterator_traits<_It>::iterator_category; }
struct __concept_of<_It> {
    using type = typename iterator_traits<_It>::iterator_category;
};
template <class _It, class _Tag>
concept __says = __is_base_of(_Tag, typename __concept_of<_It>::type);

template <class _It>
concept input_iterator =
    input_or_output_iterator<_It> && indirectly_readable<_It> &&
    __says<_It, input_iterator_tag>;
template <class _It, class _Tp>
concept output_iterator =
    input_or_output_iterator<_It> && indirectly_writable<_It, _Tp> &&
    requires(_It __i, _Tp &&__t) { *__i++ = static_cast<_Tp &&>(__t); };
template <class _It>
concept forward_iterator =
    input_iterator<_It> && __says<_It, forward_iterator_tag> &&
    incrementable<_It> && sentinel_for<_It, _It>;
template <class _It>
concept bidirectional_iterator =
    forward_iterator<_It> && __says<_It, bidirectional_iterator_tag> &&
    requires(_It __i) {
        { --__i } -> __same_as<_It &>;
        { __i-- } -> __same_as<_It>;
    };
template <class _It>
concept random_access_iterator =
    bidirectional_iterator<_It> && __says<_It, random_access_iterator_tag> &&
    totally_ordered<_It> && sized_sentinel_for<_It, _It> &&
    requires(_It __i, const _It __j, const iter_difference_t<_It> __n) {
        { __i += __n } -> __same_as<_It &>;
        { __j + __n } -> __same_as<_It>;
        { __n + __j } -> __same_as<_It>;
        { __i -= __n } -> __same_as<_It &>;
        { __j - __n } -> __same_as<_It>;
        { __j[__n] } -> __same_as<iter_reference_t<_It>>;
    };
template <class _It>
concept contiguous_iterator =
    random_access_iterator<_It> && __says<_It, contiguous_iterator_tag> &&
    __is_lvalue_reference(iter_reference_t<_It>) &&
    __is_same(iter_value_t<_It>, __remove_cvref(iter_reference_t<_It>)) &&
    requires(const _It &__i) {
        {
            __v1::__to_address(__i)
        } -> __same_as<__add_pointer(iter_reference_t<_It>)>;
    };
// (a pointer to an object is one: nothing of the above is looked at)
template <class _Tp>
inline constexpr bool __is_object_pointer =
    __is_pointer(_Tp) && __is_object(__remove_pointer(_Tp));

// [indirectcallable]
template <class _Fn, class _It>
concept indirectly_unary_invocable =
    indirectly_readable<_It> && copy_constructible<_Fn> &&
    invocable<_Fn &, iter_value_t<_It> &> &&
    invocable<_Fn &, iter_reference_t<_It>> &&
    common_reference_with<invoke_result_t<_Fn &, iter_value_t<_It> &>,
                          invoke_result_t<_Fn &, iter_reference_t<_It>>>;
template <class _Fn, class _It>
concept indirectly_regular_unary_invocable =
    indirectly_unary_invocable<_Fn, _It>;
template <class _Fn, class _It>
concept indirect_unary_predicate =
    indirectly_readable<_It> && copy_constructible<_Fn> &&
    predicate<_Fn &, iter_value_t<_It> &> &&
    predicate<_Fn &, iter_reference_t<_It>>;
template <class _Fn, class _I1, class _I2>
concept indirect_binary_predicate =
    indirectly_readable<_I1> && indirectly_readable<_I2> &&
    copy_constructible<_Fn> &&
    predicate<_Fn &, iter_value_t<_I1> &, iter_value_t<_I2> &> &&
    predicate<_Fn &, iter_value_t<_I1> &, iter_reference_t<_I2>> &&
    predicate<_Fn &, iter_reference_t<_I1>, iter_value_t<_I2> &> &&
    predicate<_Fn &, iter_reference_t<_I1>, iter_reference_t<_I2>>;
template <class _Fn, class _I1, class _I2 = _I1>
concept indirect_equivalence_relation =
    indirectly_readable<_I1> && indirectly_readable<_I2> &&
    copy_constructible<_Fn> &&
    equivalence_relation<_Fn &, iter_value_t<_I1> &, iter_value_t<_I2> &> &&
    equivalence_relation<_Fn &, iter_value_t<_I1> &, iter_reference_t<_I2>> &&
    equivalence_relation<_Fn &, iter_reference_t<_I1>, iter_value_t<_I2> &> &&
    equivalence_relation<_Fn &, iter_reference_t<_I1>, iter_reference_t<_I2>>;
template <class _Fn, class _I1, class _I2 = _I1>
concept indirect_strict_weak_order =
    indirectly_readable<_I1> && indirectly_readable<_I2> &&
    copy_constructible<_Fn> &&
    strict_weak_order<_Fn &, iter_value_t<_I1> &, iter_value_t<_I2> &> &&
    strict_weak_order<_Fn &, iter_value_t<_I1> &, iter_reference_t<_I2>> &&
    strict_weak_order<_Fn &, iter_reference_t<_I1>, iter_value_t<_I2> &> &&
    strict_weak_order<_Fn &, iter_reference_t<_I1>, iter_reference_t<_I2>>;
template <class _Fn, class... _Is>
    requires(indirectly_readable<_Is> && ...) &&
                invocable<_Fn, iter_reference_t<_Is>...>
using indirect_result_t = invoke_result_t<_Fn, iter_reference_t<_Is>...>;

// [projected]
template <class _It, class _Proj> struct __projected {
    struct type {
        using value_type = __remove_cvref(indirect_result_t<_Proj &, _It>);
        using difference_type = iter_difference_t<_It>;
        indirect_result_t<_Proj &, _It> operator*() const; // not defined
    };
};
template <indirectly_readable _It,
          indirectly_regular_unary_invocable<_It> _Proj>
using projected = typename __projected<_It, _Proj>::type;

// [alg.req]
template <class _In, class _Out>
concept indirectly_movable =
    indirectly_readable<_In> &&
    indirectly_writable<_Out, iter_rvalue_reference_t<_In>>;
template <class _In, class _Out>
concept indirectly_movable_storable =
    indirectly_movable<_In, _Out> &&
    indirectly_writable<_Out, iter_value_t<_In>> &&
    movable<iter_value_t<_In>> &&
    constructible_from<iter_value_t<_In>, iter_rvalue_reference_t<_In>> &&
    assignable_from<iter_value_t<_In> &, iter_rvalue_reference_t<_In>>;
template <class _In, class _Out>
concept indirectly_copyable = indirectly_readable<_In> &&
                              indirectly_writable<_Out, iter_reference_t<_In>>;
template <class _In, class _Out>
concept indirectly_copyable_storable =
    indirectly_copyable<_In, _Out> &&
    indirectly_writable<_Out, iter_value_t<_In> &> &&
    indirectly_writable<_Out, const iter_value_t<_In> &> &&
    indirectly_writable<_Out, iter_value_t<_In> &&> &&
    indirectly_writable<_Out, const iter_value_t<_In> &&> &&
    copyable<iter_value_t<_In>> &&
    constructible_from<iter_value_t<_In>, iter_reference_t<_In>> &&
    assignable_from<iter_value_t<_In> &, iter_reference_t<_In>>;

// [iterator.cust.swap]
namespace __ranges_iter_swap
{
template <class _I1, class _I2> void iter_swap(_I1, _I2) = delete;
template <class _Tp, class _Up>
concept __by_lookup =
    (__named<_Tp> || __named<_Up>) && requires(_Tp &&__t, _Up &&__u) {
        iter_swap(static_cast<_Tp &&>(__t), static_cast<_Up &&>(__u));
    };
template <class _Tp, class _Up>
concept __by_reference =
    indirectly_readable<_Tp> && indirectly_readable<_Up> &&
    swappable_with<iter_reference_t<_Tp>, iter_reference_t<_Up>>;
struct __iter_swap {
    template <class _Tp, class _Up>
        requires __by_lookup<_Tp, _Up>
    constexpr void operator()(_Tp &&__t, _Up &&__u) const
        noexcept(noexcept(iter_swap(static_cast<_Tp &&>(__t),
                                    static_cast<_Up &&>(__u))))
    {
        iter_swap(static_cast<_Tp &&>(__t), static_cast<_Up &&>(__u));
    }
    template <class _Tp, class _Up>
        requires(!__by_lookup<_Tp, _Up>) && __by_reference<_Tp, _Up>
    constexpr void operator()(_Tp &&__t, _Up &&__u) const
        noexcept(noexcept(ranges::swap(*__t, *__u)))
    {
        ranges::swap(*__t, *__u);
    }
    template <class _Tp, class _Up>
        requires(!__by_lookup<_Tp, _Up>) && (!__by_reference<_Tp, _Up>) &&
                indirectly_movable_storable<_Tp, _Up> &&
                indirectly_movable_storable<_Up, _Tp>
    constexpr void operator()(_Tp &&__t, _Up &&__u) const
    {
        iter_value_t<_Tp> __old(ranges::iter_move(__t));
        *__t = ranges::iter_move(__u);
        *__u = static_cast<iter_value_t<_Tp> &&>(__old);
    }
};
} // namespace __ranges_iter_swap
namespace ranges
{
inline namespace __objects
{
inline constexpr __ranges_iter_swap::__iter_swap iter_swap{};
}
} // namespace ranges

template <class _I1, class _I2 = _I1>
concept indirectly_swappable =
    indirectly_readable<_I1> && indirectly_readable<_I2> &&
    requires(const _I1 __x, const _I2 __y) {
        ranges::iter_swap(__x, __x);
        ranges::iter_swap(__y, __y);
        ranges::iter_swap(__x, __y);
        ranges::iter_swap(__y, __x);
    };
template <class _I1, class _I2, class _Rel, class _P1 = identity,
          class _P2 = identity>
concept indirectly_comparable =
    indirect_binary_predicate<_Rel, projected<_I1, _P1>, projected<_I2, _P2>>;
template <class _It>
concept permutable =
    forward_iterator<_It> && indirectly_movable_storable<_It, _It> &&
    indirectly_swappable<_It, _It>;
template <class _I1, class _I2, class _Out, class _Cmp = ranges::less,
          class _P1 = identity, class _P2 = identity>
concept mergeable =
    input_iterator<_I1> && input_iterator<_I2> && weakly_incrementable<_Out> &&
    indirectly_copyable<_I1, _Out> && indirectly_copyable<_I2, _Out> &&
    indirect_strict_weak_order<_Cmp, projected<_I1, _P1>, projected<_I2, _P2>>;
template <class _It, class _Cmp = ranges::less, class _Proj = identity>
concept sortable =
    permutable<_It> && indirect_strict_weak_order<_Cmp, projected<_It, _Proj>>;

// [default.sentinel], [unreachable.sentinel]
struct default_sentinel_t {};
inline constexpr default_sentinel_t default_sentinel{};
struct unreachable_sentinel_t {
    template <weakly_incrementable _It>
    friend constexpr bool operator==(unreachable_sentinel_t,
                                     const _It &) noexcept
    {
        return false;
    }
};
inline constexpr unreachable_sentinel_t unreachable_sentinel{};

// [move.sentinel]
template <semiregular _Sp> class move_sentinel
{
    _Sp __s;

  public:
    constexpr move_sentinel() : __s()
    {
    }
    constexpr explicit move_sentinel(_Sp __x) : __s(static_cast<_Sp &&>(__x))
    {
    }
    template <class _S2>
        requires convertible_to<const _S2 &, _Sp>
    constexpr move_sentinel(const move_sentinel<_S2> &__x) : __s(__x.base())
    {
    }
    constexpr _Sp base() const
    {
        return __s;
    }
    template <sentinel_for<_Sp> _It>
    friend constexpr bool operator==(const move_iterator<_It> &__i,
                                     const move_sentinel &__x)
    {
        return __i.base() == __x.__s;
    }
    template <sized_sentinel_for<_Sp> _It>
    friend constexpr iter_difference_t<_It>
    operator-(const move_sentinel &__x, const move_iterator<_It> &__i)
    {
        return __x.__s - __i.base();
    }
    template <sized_sentinel_for<_Sp> _It>
    friend constexpr iter_difference_t<_It>
    operator-(const move_iterator<_It> &__i, const move_sentinel &__x)
    {
        return __i.base() - __x.__s;
    }
};

// [iterators.counted]
template <class _It> struct __counted_types {};
template <input_iterator _It> struct __counted_types<_It> {
    using value_type = iter_value_t<_It>;
};
template <input_or_output_iterator _It>
class counted_iterator : public __counted_types<_It>
{
    _It __i;
    iter_difference_t<_It> __n = 0;
    template <input_or_output_iterator> friend class counted_iterator;

  public:
    using iterator_type = _It;
    using difference_type = iter_difference_t<_It>;
    constexpr counted_iterator()
        requires default_initializable<_It>
        : __i()
    {
    }
    constexpr counted_iterator(_It __x, difference_type __k)
        : __i(static_cast<_It &&>(__x)), __n(__k)
    {
    }
    template <class _I2>
        requires convertible_to<const _I2 &, _It>
    constexpr counted_iterator(const counted_iterator<_I2> &__x)
        : __i(__x.__i), __n(__x.__n)
    {
    }
    constexpr const _It &base() const & noexcept
    {
        return __i;
    }
    constexpr _It base() &&
    {
        return static_cast<_It &&>(__i);
    }
    constexpr difference_type count() const noexcept
    {
        return __n;
    }
    constexpr decltype(auto) operator*()
    {
        return *__i;
    }
    constexpr decltype(auto) operator*() const
        requires __dereferenceable<const _It>
    {
        return *__i;
    }
    constexpr auto operator->() const noexcept
        requires contiguous_iterator<_It>
    {
        return __v1::__to_address(__i);
    }
    constexpr counted_iterator &operator++()
    {
        ++__i;
        --__n;
        return *this;
    }
    constexpr decltype(auto) operator++(int)
    {
        if constexpr (forward_iterator<_It>) {
            counted_iterator __old = *this;
            ++*this;
            return __old;
        } else {
            --__n;
            return __i++;
        }
    }
    constexpr counted_iterator &operator--()
        requires bidirectional_iterator<_It>
    {
        --__i;
        ++__n;
        return *this;
    }
    constexpr counted_iterator operator--(int)
        requires bidirectional_iterator<_It>
    {
        counted_iterator __old = *this;
        --*this;
        return __old;
    }
    constexpr counted_iterator operator+(difference_type __k) const
        requires random_access_iterator<_It>
    {
        return counted_iterator(__i + __k, __n - __k);
    }
    friend constexpr counted_iterator operator+(difference_type __k,
                                                const counted_iterator &__x)
        requires random_access_iterator<_It>
    {
        return __x + __k;
    }
    constexpr counted_iterator &operator+=(difference_type __k)
        requires random_access_iterator<_It>
    {
        __i += __k;
        __n -= __k;
        return *this;
    }
    constexpr counted_iterator operator-(difference_type __k) const
        requires random_access_iterator<_It>
    {
        return counted_iterator(__i - __k, __n + __k);
    }
    template <common_with<_It> _I2>
    friend constexpr iter_difference_t<_I2>
    operator-(const counted_iterator &__x, const counted_iterator<_I2> &__y)
    {
        return __y.count() - __x.count();
    }
    friend constexpr difference_type operator-(const counted_iterator &__x,
                                               default_sentinel_t)
    {
        return -__x.__n;
    }
    friend constexpr difference_type operator-(default_sentinel_t,
                                               const counted_iterator &__x)
    {
        return __x.__n;
    }
    constexpr counted_iterator &operator-=(difference_type __k)
        requires random_access_iterator<_It>
    {
        __i -= __k;
        __n += __k;
        return *this;
    }
    constexpr decltype(auto) operator[](difference_type __k) const
        requires random_access_iterator<_It>
    {
        return __i[__k];
    }
    template <common_with<_It> _I2>
    friend constexpr bool operator==(const counted_iterator &__x,
                                     const counted_iterator<_I2> &__y)
    {
        return __x.count() == __y.count();
    }
    friend constexpr bool operator==(const counted_iterator &__x,
                                     default_sentinel_t)
    {
        return __x.__n == 0;
    }
    template <common_with<_It> _I2>
    friend constexpr strong_ordering
    operator<=>(const counted_iterator &__x, const counted_iterator<_I2> &__y)
    {
        return __y.count() <=> __x.count();
    }
    friend constexpr iter_rvalue_reference_t<_It>
    iter_move(const counted_iterator &__x)
        requires input_iterator<_It>
    {
        return ranges::iter_move(__x.__i);
    }
};
template <input_iterator _It>
    requires(!__traits_are_ours<_It>)
struct iterator_traits<counted_iterator<_It>> : iterator_traits<_It> {
    using pointer = conditional_t<contiguous_iterator<_It>,
                                  __add_pointer(iter_reference_t<_It>), void>;
};

} // namespace __v1
} // namespace std

#include <__v/range_access.h>
