// zip_view [range.zip]: the elements of several ranges side by side (C++23).
#pragma once
#include <ranges>
#include <tuple>

namespace std
{
inline namespace __v1
{
namespace ranges
{

template <bool __c, class _Vw>
using __const_if = conditional_t<__c, const _Vw, _Vw>;
template <class... _Rs>
concept __zip_is_common =
    (sizeof...(_Rs) == 1 && (common_range<_Rs> && ...)) ||
    (!(bidirectional_range<_Rs> && ...) && (common_range<_Rs> && ...)) ||
    ((random_access_range<_Rs> && ...) && (sized_range<_Rs> && ...));

// [range.zip.iterator]: no C++17 category unless all can be gone through twice
template <class... _Rs> struct __zip_category {};
template <class... _Rs>
    requires(forward_range<_Rs> && ...)
struct __zip_category<_Rs...> {
    using iterator_category = input_iterator_tag;
};
template <class... _Rs> struct __zip_sentinel;
// _Rs: the views, const where the zip_view is
template <class... _Rs> struct __zip_iterator : __zip_category<_Rs...> {
    using iterator_concept = conditional_t<
        (random_access_range<_Rs> && ...), random_access_iterator_tag,
        conditional_t<(bidirectional_range<_Rs> && ...),
                      bidirectional_iterator_tag,
                      conditional_t<(forward_range<_Rs> && ...),
                                    forward_iterator_tag, input_iterator_tag>>>;
    using value_type = tuple<range_value_t<_Rs>...>;
    using difference_type = common_type_t<range_difference_t<_Rs>...>;

    tuple<iterator_t<_Rs>...> __i;

    __zip_iterator() = default;
    constexpr explicit __zip_iterator(iterator_t<_Rs>... __x)
        : __i(static_cast<iterator_t<_Rs> &&>(__x)...)
    {
    }
    template <class... _Os>
        requires(sizeof...(_Os) == sizeof...(_Rs) &&
                 (__constant_of<_Os, _Rs> && ...))
    constexpr __zip_iterator(__zip_iterator<_Os...> __x)
        : __i(static_cast<tuple<iterator_t<_Os>...> &&>(__x.__i))
    {
    }

    constexpr auto operator*() const
    {
        return __v1::apply(
            [](auto &...__p) {
                return tuple<range_reference_t<_Rs>...>(*__p...);
            },
            __i);
    }
    constexpr auto operator[](difference_type __n) const
        requires(random_access_range<_Rs> && ...)
    {
        return *(*this + __n);
    }
    constexpr __zip_iterator &operator++()
    {
        __v1::apply([](auto &...__p) { (++__p, ...); }, __i);
        return *this;
    }
    constexpr void operator++(int)
    {
        ++*this;
    }
    constexpr __zip_iterator operator++(int)
        requires(forward_range<_Rs> && ...)
    {
        __zip_iterator __old = *this;
        ++*this;
        return __old;
    }
    constexpr __zip_iterator &operator--()
        requires(bidirectional_range<_Rs> && ...)
    {
        __v1::apply([](auto &...__p) { (--__p, ...); }, __i);
        return *this;
    }
    constexpr __zip_iterator operator--(int)
        requires(bidirectional_range<_Rs> && ...)
    {
        __zip_iterator __old = *this;
        --*this;
        return __old;
    }
    constexpr __zip_iterator &operator+=(difference_type __n)
        requires(random_access_range<_Rs> && ...)
    {
        __v1::apply(
            [&](auto &...__p) {
                ((__p += static_cast<range_difference_t<_Rs>>(__n)), ...);
            },
            __i);
        return *this;
    }
    constexpr __zip_iterator &operator-=(difference_type __n)
        requires(random_access_range<_Rs> && ...)
    {
        __v1::apply(
            [&](auto &...__p) {
                ((__p -= static_cast<range_difference_t<_Rs>>(__n)), ...);
            },
            __i);
        return *this;
    }
    friend constexpr __zip_iterator operator+(__zip_iterator __x,
                                              difference_type __n)
        requires(random_access_range<_Rs> && ...)
    {
        return __x += __n;
    }
    friend constexpr __zip_iterator operator+(difference_type __n,
                                              __zip_iterator __x)
        requires(random_access_range<_Rs> && ...)
    {
        return __x += __n;
    }
    friend constexpr __zip_iterator operator-(__zip_iterator __x,
                                              difference_type __n)
        requires(random_access_range<_Rs> && ...)
    {
        return __x -= __n;
    }
    friend constexpr difference_type operator-(const __zip_iterator &__x,
                                               const __zip_iterator &__y)
        requires(sized_sentinel_for<iterator_t<_Rs>, iterator_t<_Rs>> && ...)
    {
        return __nearest<difference_type>(__x.__i, __y.__i,
                                          index_sequence_for<_Rs...>());
    }
    // (the shortest range ends all: of ranges that go one way or end at different places, one iterator at its end is
    // enough)
    friend constexpr bool operator==(const __zip_iterator &__x,
                                     const __zip_iterator &__y)
        requires(equality_comparable<iterator_t<_Rs>> && ...)
    {
        if constexpr ((bidirectional_range<_Rs> && ...))
            return __x.__i == __y.__i;
        else
            return __meets(__x.__i, __y.__i, index_sequence_for<_Rs...>());
    }
    friend constexpr auto operator<=>(const __zip_iterator &__x,
                                      const __zip_iterator &__y)
        requires(random_access_range<_Rs> && ...)
    {
        return __x.__i <=> __y.__i;
    }
    friend constexpr auto iter_move(const __zip_iterator &__x) noexcept(
        (noexcept(ranges::iter_move(declval<const iterator_t<_Rs> &>())) &&
         ...) &&
        (is_nothrow_move_constructible_v<range_rvalue_reference_t<_Rs>> && ...))
    {
        return __v1::apply(
            [](auto &...__p) {
                return tuple<range_rvalue_reference_t<_Rs>...>(
                    ranges::iter_move(__p)...);
            },
            __x.__i);
    }
    friend constexpr void
    iter_swap(const __zip_iterator &__x, const __zip_iterator &__y) noexcept(
        (noexcept(ranges::iter_swap(declval<const iterator_t<_Rs> &>(),
                                    declval<const iterator_t<_Rs> &>())) &&
         ...))
        requires(indirectly_swappable<iterator_t<_Rs>> && ...)
    {
        __swap_each(__x.__i, __y.__i, index_sequence_for<_Rs...>());
    }

    // (for the sentinel too)
    template <class _A, class _B, size_t... __k>
    static constexpr bool __meets(const _A &__a, const _B &__b,
                                  index_sequence<__k...>)
    {
        return (static_cast<bool>(__v1::get<__k>(__a) == __v1::get<__k>(__b)) ||
                ...);
    }
    template <class _D, class _A, class _B, size_t... __k>
    static constexpr _D __nearest(const _A &__a, const _B &__b,
                                  index_sequence<__k...>)
    {
        const _D __d[] = {
            static_cast<_D>(__v1::get<__k>(__a) - __v1::get<__k>(__b))...};
        _D __best = __d[0];
        for (const _D __one : __d)
            if ((__one < 0 ? -__one : __one) < (__best < 0 ? -__best : __best))
                __best = __one;
        return __best;
    }

  private:
    template <class _A, size_t... __k>
    static constexpr void __swap_each(const _A &__a, const _A &__b,
                                      index_sequence<__k...>)
    {
        (ranges::iter_swap(__v1::get<__k>(__a), __v1::get<__k>(__b)), ...);
    }
};

// [range.zip.sentinel]
template <class... _Rs> struct __zip_sentinel {
    tuple<sentinel_t<_Rs>...> __e;

    __zip_sentinel() = default;
    constexpr explicit __zip_sentinel(sentinel_t<_Rs>... __x)
        : __e(static_cast<sentinel_t<_Rs> &&>(__x)...)
    {
    }
    template <class... _Os>
        requires(sizeof...(_Os) == sizeof...(_Rs) &&
                 ((__is_same(const _Os, _Rs) &&
                   convertible_to<sentinel_t<_Os>, sentinel_t<_Rs>>) &&
                  ...))
    constexpr __zip_sentinel(__zip_sentinel<_Os...> __x)
        : __e(static_cast<tuple<sentinel_t<_Os>...> &&>(__x.__e))
    {
    }
    template <class... _Is>
        requires(sizeof...(_Is) == sizeof...(_Rs) &&
                 (sentinel_for<sentinel_t<_Rs>, iterator_t<_Is>> && ...))
    friend constexpr bool operator==(const __zip_iterator<_Is...> &__x,
                                     const __zip_sentinel &__y)
    {
        return __x.__meets(__x.__i, __y.__e, index_sequence_for<_Rs...>());
    }
    template <class... _Is>
        requires(sizeof...(_Is) == sizeof...(_Rs) &&
                 (sized_sentinel_for<sentinel_t<_Rs>, iterator_t<_Is>> && ...))
    friend constexpr common_type_t<range_difference_t<_Is>...>
    operator-(const __zip_iterator<_Is...> &__x, const __zip_sentinel &__y)
    {
        return __x
            .template __nearest<common_type_t<range_difference_t<_Is>...>>(
                __x.__i, __y.__e, index_sequence_for<_Rs...>());
    }
    template <class... _Is>
        requires(sizeof...(_Is) == sizeof...(_Rs) &&
                 (sized_sentinel_for<sentinel_t<_Rs>, iterator_t<_Is>> && ...))
    friend constexpr common_type_t<range_difference_t<_Is>...>
    operator-(const __zip_sentinel &__y, const __zip_iterator<_Is...> &__x)
    {
        return -(__x - __y);
    }
};

// [range.zip.view]
template <input_range... _Vs>
    requires((view<_Vs> && ...) && sizeof...(_Vs) > 0)
class zip_view : public view_interface<zip_view<_Vs...>>
{
    tuple<_Vs...> __r;

    template <class... _Rs, class _Tuple>
    static constexpr auto __first(_Tuple &__t)
    {
        return __v1::apply(
            [](auto &...__v) {
                return __zip_iterator<_Rs...>(ranges::begin(__v)...);
            },
            __t);
    }
    template <class... _Rs, class _Self>
    static constexpr auto __last(_Self &__s)
    {
        auto &__t = __s.__r;
        if constexpr (!__zip_is_common<_Rs...>)
            return __v1::apply(
                [](auto &...__v) {
                    return __zip_sentinel<_Rs...>(ranges::end(__v)...);
                },
                __t);
        else if constexpr ((random_access_range<_Rs> && ...))
            return __first<_Rs...>(__t) +
                   static_cast<common_type_t<range_difference_t<_Rs>...>>(
                       __s.size());
        else
            return __v1::apply(
                [](auto &...__v) {
                    return __zip_iterator<_Rs...>(ranges::end(__v)...);
                },
                __t);
    }
    template <class _Tuple> static constexpr auto __least(_Tuple &__t)
    {
        return __v1::apply(
            [](auto &...__v) {
                using _C = make_unsigned_t<
                    common_type_t<decltype(ranges::size(__v))...>>;
                const _C __n[] = {static_cast<_C>(ranges::size(__v))...};
                _C __min = __n[0];
                for (const _C __one : __n)
                    __min = __one < __min ? __one : __min;
                return __min;
            },
            __t);
    }

  public:
    zip_view() = default;
    constexpr explicit zip_view(_Vs... __v) : __r(static_cast<_Vs &&>(__v)...)
    {
    }
    constexpr auto begin()
        requires(!(__simple_view<_Vs> && ...))
    {
        return __first<_Vs...>(__r);
    }
    constexpr auto begin() const
        requires(range<const _Vs> && ...)
    {
        return __first<const _Vs...>(__r);
    }
    constexpr auto end()
        requires(!(__simple_view<_Vs> && ...))
    {
        return __last<_Vs...>(*this);
    }
    constexpr auto end() const
        requires(range<const _Vs> && ...)
    {
        return __last<const _Vs...>(*this);
    }
    constexpr auto size()
        requires(sized_range<_Vs> && ...)
    {
        return __least(__r);
    }
    constexpr auto size() const
        requires(sized_range<const _Vs> && ...)
    {
        return __least(__r);
    }
};
template <class... _Rs> zip_view(_Rs &&...) -> zip_view<views::all_t<_Rs>...>;
template <class... _Vs>
inline constexpr bool enable_borrowed_range<zip_view<_Vs...>> =
    (enable_borrowed_range<_Vs> && ...);

namespace views
{
// [range.zip.overview]
struct __zip {
    constexpr auto operator()() const noexcept
    {
        return empty_view<tuple<>>();
    }
    template <class... _Rs>
        requires(sizeof...(_Rs) > 0 &&
                 requires(_Rs &&...__r) {
                     zip_view<all_t<_Rs>...>(static_cast<_Rs &&>(__r)...);
                 })
    constexpr auto operator()(_Rs &&...__r) const
    {
        return zip_view<all_t<_Rs>...>(static_cast<_Rs &&>(__r)...);
    }
};
inline constexpr __zip zip{};
} // namespace views
} // namespace ranges
} // namespace __v1
} // namespace std
