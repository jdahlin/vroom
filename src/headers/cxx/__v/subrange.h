// The class that a view derives from, and the view of an iterator and its end, which the algorithms answer with.
#pragma once
#include <__v/range_access.h>

namespace std
{
inline namespace __v1
{
namespace ranges
{

// [view.interface]
template <class _Dp>
    requires __is_class
(_Dp) && same_as<_Dp, __remove_cv(_Dp)> class view_interface
{
    constexpr _Dp &__d() noexcept
    {
        return static_cast<_Dp &>(*this);
    }
    constexpr const _Dp &__d() const noexcept
    {
        return static_cast<const _Dp &>(*this);
    }

  public:
    constexpr bool empty()
        requires sized_range<_Dp> || forward_range<_Dp>
    {
        if constexpr (sized_range<_Dp>)
            return ranges::size(__d()) == 0;
        else
            return ranges::begin(__d()) == ranges::end(__d());
    }
    constexpr bool empty() const
        requires sized_range<const _Dp> || forward_range<const _Dp>
    {
        if constexpr (sized_range<const _Dp>)
            return ranges::size(__d()) == 0;
        else
            return ranges::begin(__d()) == ranges::end(__d());
    }
    constexpr explicit operator bool()
        requires requires(_Dp &__x) { ranges::empty(__x); }
    {
        return !ranges::empty(__d());
    }
    constexpr explicit operator bool() const
        requires requires(const _Dp &__x) { ranges::empty(__x); }
    {
        return !ranges::empty(__d());
    }
    constexpr auto data()
        requires contiguous_iterator<iterator_t<_Dp>>
    {
        return __v1::__to_address(ranges::begin(__d()));
    }
    constexpr auto data() const
        requires range<const _Dp> && contiguous_iterator<iterator_t<const _Dp>>
    {
        return __v1::__to_address(ranges::begin(__d()));
    }
    constexpr auto size()
        requires forward_range<_Dp> &&
                 sized_sentinel_for<sentinel_t<_Dp>, iterator_t<_Dp>>
    {
        return __ranges_access::__as_unsigned(ranges::end(__d()) -
                                              ranges::begin(__d()));
    }
    constexpr auto size() const
        requires forward_range<const _Dp> &&
                 sized_sentinel_for<sentinel_t<const _Dp>,
                                    iterator_t<const _Dp>>
    {
        return __ranges_access::__as_unsigned(ranges::end(__d()) -
                                              ranges::begin(__d()));
    }
    constexpr decltype(auto) front()
        requires forward_range<_Dp>
    {
        return *ranges::begin(__d());
    }
    constexpr decltype(auto) front() const
        requires forward_range<const _Dp>
    {
        return *ranges::begin(__d());
    }
    constexpr decltype(auto) back()
        requires bidirectional_range<_Dp> && common_range<_Dp>
    {
        return *ranges::prev(ranges::end(__d()));
    }
    constexpr decltype(auto) back() const
        requires bidirectional_range<const _Dp> && common_range<const _Dp>
    {
        return *ranges::prev(ranges::end(__d()));
    }
    template <random_access_range _Rng = _Dp>
    constexpr decltype(auto) operator[](range_difference_t<_Rng> __n)
    {
        return ranges::begin(__d())[__n];
    }
    template <random_access_range _Rng = const _Dp>
    constexpr decltype(auto) operator[](range_difference_t<_Rng> __n) const
    {
        return ranges::begin(__d())[__n];
    }
#if __cplusplus > 202002L
    constexpr auto cbegin()
    {
        return ranges::cbegin(__d());
    }
    constexpr auto cbegin() const
        requires range<const _Dp>
    {
        return ranges::cbegin(__d());
    }
    constexpr auto cend()
    {
        return ranges::cend(__d());
    }
    constexpr auto cend() const
        requires range<const _Dp>
    {
        return ranges::cend(__d());
    }
#endif
};

// [range.subrange]
enum class subrange_kind : bool { unsized, sized };
template <class _From, class _To>
concept __array_of_other = __is_pointer(_From) && __is_pointer(_To) &&
                           !__is_convertible(__remove_pointer(_From) (*)[],
                                             __remove_pointer(_To) (*)[]);
template <class _From, class _To>
concept __converts_as_iterator =
    convertible_to<_From, _To> &&
    !__array_of_other<__decay(_From), __decay(_To)>;
template <class _Tp>
concept __two_values = !range<_Tp> && !__is_reference(_Tp) && requires {
    typename tuple_size<_Tp>::type;
} && tuple_size<_Tp>::value == 2;
template <input_or_output_iterator _It, sentinel_for<_It> _Sp = _It,
          subrange_kind _Kind = sized_sentinel_for<_Sp, _It>
                                    ? subrange_kind::sized
                                    : subrange_kind::unsized>
    requires(_Kind == subrange_kind::sized || !sized_sentinel_for<_Sp, _It>)
class subrange : public view_interface<subrange<_It, _Sp, _Kind>>
{
    static constexpr bool __stores =
        _Kind == subrange_kind::sized && !sized_sentinel_for<_Sp, _It>;
    using _Size = __make_unsigned(iter_difference_t<_It>);
    struct __no_size {
        constexpr __no_size(auto...)
        {
        }
    };
    _It __b = _It();
    _Sp __e = _Sp();
    [[no_unique_address]] conditional_t<__stores, _Size, __no_size> __n{};

  public:
    subrange()
        requires default_initializable<_It>
    = default;
    constexpr subrange(__converts_as_iterator<_It> auto __i, _Sp __s)
        requires(!__stores)
        : __b(static_cast<decltype(__i) &&>(__i)), __e(__s)
    {
    }
    constexpr subrange(__converts_as_iterator<_It> auto __i, _Sp __s, _Size __k)
        requires(_Kind == subrange_kind::sized)
        : __b(static_cast<decltype(__i) &&>(__i)), __e(__s), __n(__k)
    {
    }
    template <class _Rng>
        requires(!__is_same(__remove_cvref(_Rng), subrange)) &&
                borrowed_range<_Rng> &&
                __converts_as_iterator<iterator_t<_Rng>, _It> &&
                convertible_to<sentinel_t<_Rng>, _Sp> &&
                (!__stores || sized_range<_Rng>)
    constexpr subrange(_Rng &&__r)
        : subrange(__from(), __r, bool_constant<__stores>())
    {
    }
    template <borrowed_range _Rng>
        requires __converts_as_iterator<iterator_t<_Rng>, _It> &&
                 convertible_to<sentinel_t<_Rng>, _Sp> &&
                 (_Kind == subrange_kind::sized)
    constexpr subrange(_Rng &&__r, _Size __k)
        : subrange(ranges::begin(__r), ranges::end(__r), __k)
    {
    }
    template <class _Pair>
        requires __two_values<_Pair> && __is_constructible
    (_Pair, const _It &, const _Sp &) &&
        (!__is_same(__remove_cv(_Pair), subrange)) constexpr
        operator _Pair() const
    {
        return _Pair(__b, __e);
    }
    constexpr _It begin() const
        requires copyable<_It>
    {
        return __b;
    }
    [[nodiscard]] constexpr _It begin()
        requires(!copyable<_It>)
    {
        return static_cast<_It &&>(__b);
    }
    constexpr _Sp end() const
    {
        return __e;
    }
    constexpr bool empty() const
    {
        return __b == __e;
    }
    constexpr _Size size() const
        requires(_Kind == subrange_kind::sized)
    {
        if constexpr (__stores)
            return __n;
        else
            return static_cast<_Size>(__e - __b);
    }
    [[nodiscard]] constexpr subrange
    next(iter_difference_t<_It> __k = 1) const &
        requires forward_iterator<_It>
    {
        subrange __x = *this;
        __x.advance(__k);
        return __x;
    }
    [[nodiscard]] constexpr subrange next(iter_difference_t<_It> __k = 1) &&
    {
        advance(__k);
        return static_cast<subrange &&>(*this);
    }
    [[nodiscard]] constexpr subrange prev(iter_difference_t<_It> __k = 1) const
        requires bidirectional_iterator<_It>
    {
        subrange __x = *this;
        __x.advance(-__k);
        return __x;
    }
    constexpr subrange &advance(iter_difference_t<_It> __k)
    {
        if constexpr (bidirectional_iterator<_It>)
            if (__k < 0) {
                ranges::advance(__b, __k);
                if constexpr (__stores)
                    __n += static_cast<_Size>(-__k);
                return *this;
            }
        const auto __left = ranges::advance(__b, __k, __e);
        if constexpr (__stores)
            __n -= static_cast<_Size>(__k - __left);
        return *this;
    }

  private:
    struct __from {};
    template <class _Rng>
    constexpr subrange(__from, _Rng &__r, true_type)
        : __b(ranges::begin(__r)), __e(ranges::end(__r)),
          __n(static_cast<_Size>(ranges::size(__r)))
    {
    }
    template <class _Rng>
    constexpr subrange(__from, _Rng &__r, false_type)
        : __b(ranges::begin(__r)), __e(ranges::end(__r))
    {
    }
};
template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
subrange(_It, _Sp) -> subrange<_It, _Sp>;
template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
subrange(_It, _Sp, __make_unsigned(iter_difference_t<_It>))
    -> subrange<_It, _Sp, subrange_kind::sized>;
template <class _Rng>
inline constexpr subrange_kind __kind_of =
    sized_range<_Rng> || sized_sentinel_for<sentinel_t<_Rng>, iterator_t<_Rng>>
        ? subrange_kind::sized
        : subrange_kind::unsized;
template <borrowed_range _Rng>
subrange(_Rng &&)
    -> subrange<iterator_t<_Rng>, sentinel_t<_Rng>, __kind_of<_Rng>>;
template <borrowed_range _Rng>
subrange(_Rng &&, __make_unsigned(range_difference_t<_Rng>))
    -> subrange<iterator_t<_Rng>, sentinel_t<_Rng>, subrange_kind::sized>;
template <class _It, class _Sp, subrange_kind _Kind>
inline constexpr bool enable_borrowed_range<subrange<_It, _Sp, _Kind>> = true;
template <size_t __n, class _It, class _Sp, subrange_kind _Kind>
    requires(__n < 2)
constexpr auto get(const subrange<_It, _Sp, _Kind> &__r)
{
    if constexpr (__n == 0)
        return __r.begin();
    else
        return __r.end();
}
template <size_t __n, class _It, class _Sp, subrange_kind _Kind>
    requires(__n < 2)
constexpr auto get(subrange<_It, _Sp, _Kind> &&__r)
{
    if constexpr (__n == 0)
        return __r.begin();
    else
        return __r.end();
}
template <range _Rng>
using borrowed_subrange_t =
    conditional_t<borrowed_range<_Rng>, subrange<iterator_t<_Rng>>, dangling>;

} // namespace ranges
using ranges::get;

template <class _It, class _Sp, ranges::subrange_kind _Kind>
struct tuple_size<ranges::subrange<_It, _Sp, _Kind>>
    : integral_constant<size_t, 2> {};
template <class _It, class _Sp, ranges::subrange_kind _Kind>
struct tuple_element<0, ranges::subrange<_It, _Sp, _Kind>> {
    using type = _It;
};
template <class _It, class _Sp, ranges::subrange_kind _Kind>
struct tuple_element<1, ranges::subrange<_It, _Sp, _Kind>> {
    using type = _Sp;
};
template <class _It, class _Sp, ranges::subrange_kind _Kind>
struct tuple_element<0, const ranges::subrange<_It, _Sp, _Kind>> {
    using type = _It;
};
template <class _It, class _Sp, ranges::subrange_kind _Kind>
struct tuple_element<1, const ranges::subrange<_It, _Sp, _Kind>> {
    using type = _Sp;
};

} // namespace __v1
} // namespace std
