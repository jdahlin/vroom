// What a range is [range.access], [range.req], and the operations of iterators on one [range.iter.ops].
#pragma once
#include <__v/iterator_concepts.h>

namespace std
{
inline namespace __v1
{
template <class, size_t> class span;
template <class, class> class basic_string_view;

namespace ranges
{
template <class _Tp> inline constexpr bool enable_borrowed_range = false;
template <class _Tp> inline constexpr bool disable_sized_range = false;
template <class _Tp, size_t __n>
inline constexpr bool enable_borrowed_range<span<_Tp, __n>> = true;
template <class _Ch, class _Tr>
inline constexpr bool enable_borrowed_range<basic_string_view<_Ch, _Tr>> = true;
} // namespace ranges

template <class _Tp>
concept __may_borrow = __is_lvalue_reference(_Tp) ||
                       ranges::enable_borrowed_range<__remove_cvref(_Tp)>;
template <class _Tp> constexpr __decay(_Tp) __decayed(_Tp &&__t)
{
    return static_cast<_Tp &&>(__t);
}

template <class _Tp> constexpr _Tp &__as_lvalue(_Tp &&__t) noexcept
{
    return static_cast<_Tp &>(__t);
}

// Each of begin, end, ... is an object: of an array, a member, or a function that the argument finds.
namespace __ranges_access
{
void begin() = delete;
void end() = delete;
void rbegin() = delete;
void rend() = delete;
void size() = delete;

#define _VXX_ACCESS(__name, __condition, __array)                              \
    template <class _Tp>                                                       \
    concept __##__name##_member = __may_borrow<_Tp> && requires(_Tp &__t) {    \
        { __v1::__decayed(__t.__name()) } -> __condition;                      \
    };                                                                         \
    template <class _Tp>                                                       \
    concept __##__name##_lookup =                                              \
        __may_borrow<_Tp> && !__##__name##_member<_Tp> && __named<_Tp> &&      \
        requires(_Tp &__t) {                                                   \
            { __v1::__decayed(__name(__t)) } -> __condition;                   \
        };                                                                     \
    struct __##__name {                                                        \
        template <class _Tp, size_t __n>                                       \
        constexpr auto operator()(_Tp (&__t)[__n]) const noexcept              \
        {                                                                      \
            return __array;                                                    \
        }                                                                      \
        template <class _Tp>                                                   \
            requires __                                                        \
        ##__name##_member<_Tp> constexpr auto operator()(_Tp &&__t) const      \
            noexcept(noexcept(__v1::__decayed(__t.__name())))                  \
        {                                                                      \
            return __t.__name();                                               \
        }                                                                      \
        template <class _Tp>                                                   \
            requires __                                                        \
        ##__name##_lookup<_Tp> constexpr auto operator()(_Tp &&__t) const      \
            noexcept(noexcept(__v1::__decayed(__name(__t))))                   \
        {                                                                      \
            return __name(__t);                                                \
        }                                                                      \
    };                                                                         \
    } /* namespace __ranges_access */                                          \
    namespace ranges                                                           \
    {                                                                          \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __ranges_access::__##__name __name{};                     \
    }                                                                          \
    }                                                                          \
    namespace __ranges_access                                                  \
    {
_VXX_ACCESS(begin, input_or_output_iterator, __t + 0)
_VXX_ACCESS(end, sentinel_for<decltype(ranges::begin(__t))>, __t + __n)
#undef _VXX_ACCESS

template <class _Tp>
concept __rbegin_member = __may_borrow<_Tp> && requires(_Tp &__t) {
    { __v1::__decayed(__t.rbegin()) } -> input_or_output_iterator;
};
template <class _Tp>
concept __rbegin_lookup = __may_borrow<_Tp> && !__rbegin_member<_Tp> &&
                          __named<_Tp> && requires(_Tp &__t) {
                              {
                                  __v1::__decayed(rbegin(__t))
                              } -> input_or_output_iterator;
                          };
template <class _Tp>
concept __reversible = __may_borrow<_Tp> && !__rbegin_member<_Tp> &&
                       !__rbegin_lookup<_Tp> && requires(_Tp &__t) {
                           { ranges::begin(__t) } -> bidirectional_iterator;
                           {
                               ranges::end(__t)
                           } -> __same_as<decltype(ranges::begin(__t))>;
                       };
struct __rbegin {
    template <class _Tp>
        requires __rbegin_member<_Tp> || __rbegin_lookup<_Tp> ||
                 __reversible<_Tp>
    constexpr auto operator()(_Tp &&__t) const
    {
        if constexpr (__rbegin_member<_Tp>)
            return __t.rbegin();
        else if constexpr (__rbegin_lookup<_Tp>)
            return rbegin(__t);
        else
            return __v1::make_reverse_iterator(ranges::end(__t));
    }
};
struct __rend {
    template <class _Tp>
        requires __rbegin_member<_Tp> || __rbegin_lookup<_Tp> ||
                 __reversible<_Tp>
    constexpr auto operator()(_Tp &&__t) const
    {
        if constexpr (__rbegin_member<_Tp>)
            return __t.rend();
        else if constexpr (__rbegin_lookup<_Tp>)
            return rend(__t);
        else
            return __v1::make_reverse_iterator(ranges::begin(__t));
    }
};

// [range.prim.size]
template <class _Tp>
concept __may_ask_size = !ranges::disable_sized_range<__remove_cvref(_Tp)>;
template <class _Tp>
concept __number =
    __is_integral(__remove_cvref(_Tp)) && !__is_same(__remove_cvref(_Tp), bool);
template <class _Tp>
concept __size_member = __may_ask_size<_Tp> && requires(_Tp &&__t) {
    { __v1::__decayed(__t.size()) } -> __number;
};
template <class _Tp>
concept __size_lookup = __may_ask_size<_Tp> && !__size_member<_Tp> &&
                        __named<_Tp> && requires(_Tp &&__t) {
                            { __v1::__decayed(size(__t)) } -> __number;
                        };
template <class _Tp>
concept __size_between =
    !__size_member<_Tp> && !__size_lookup<_Tp> && requires(_Tp &&__t) {
        { ranges::begin(__t) } -> forward_iterator;
        {
            ranges::end(__t)
        } -> sized_sentinel_for<decltype(ranges::begin(__t))>;
    };
template <class _Tp>
constexpr __make_unsigned(_Tp) __as_unsigned(_Tp __x) noexcept
{
    return static_cast<__make_unsigned(_Tp)>(__x);
}
struct __size {
    template <class _Tp, size_t __n>
    constexpr size_t operator()(_Tp (&)[__n]) const noexcept
    {
        return __n;
    }
    template <class _Tp, size_t __n>
    constexpr size_t operator()(_Tp (&&)[__n]) const noexcept
    {
        return __n;
    }
    template <class _Tp>
        requires __size_member<_Tp>
    constexpr auto operator()(_Tp &&__t) const noexcept(noexcept(__t.size()))
    {
        return __t.size();
    }
    template <class _Tp>
        requires __size_lookup<_Tp>
    constexpr auto operator()(_Tp &&__t) const noexcept(noexcept(size(__t)))
    {
        return size(__t);
    }
    template <class _Tp>
        requires(!__is_array(__remove_reference_t(_Tp))) && __size_between<_Tp>
    constexpr auto operator()(_Tp &&__t) const
        noexcept(noexcept(ranges::end(__t) - ranges::begin(__t)))
    {
        return __ranges_access::__as_unsigned(ranges::end(__t) -
                                              ranges::begin(__t));
    }
};
} // namespace __ranges_access
namespace ranges
{
inline namespace __objects
{
inline constexpr __ranges_access::__rbegin rbegin{};
inline constexpr __ranges_access::__rend rend{};
inline constexpr __ranges_access::__size size{};
} // namespace __objects

// [range.req]
template <class _Tp>
concept range = requires(_Tp &__t) {
    ranges::begin(__t);
    ranges::end(__t);
};
template <class _Tp>
concept borrowed_range = range<_Tp> && __may_borrow<_Tp>;
template <class _Tp>
using iterator_t = decltype(ranges::begin(declval<_Tp &>()));
template <range _Rng>
using sentinel_t = decltype(ranges::end(declval<_Rng &>()));
template <range _Rng>
using range_difference_t = iter_difference_t<iterator_t<_Rng>>;
template <range _Rng> using range_value_t = iter_value_t<iterator_t<_Rng>>;
template <range _Rng>
using range_reference_t = iter_reference_t<iterator_t<_Rng>>;
template <range _Rng>
using range_rvalue_reference_t = iter_rvalue_reference_t<iterator_t<_Rng>>;
template <range _Rng>
using range_common_reference_t = iter_common_reference_t<iterator_t<_Rng>>;
template <class _Tp>
concept sized_range = range<_Tp> && requires(_Tp &__t) { ranges::size(__t); };
template <sized_range _Rng>
using range_size_t = decltype(ranges::size(declval<_Rng &>()));

struct view_base {};
template <class _Dp>
    requires __is_class
(_Dp) && same_as<_Dp, __remove_cv(_Dp)> class view_interface;
// (derived from view_interface<U>, for one U)
template <class _Tp>
concept __has_interface =
    requires(_Tp &__t) { []<class _Up>(const view_interface<_Up> &) {}(__t); };
template <class _Tp>
inline constexpr bool enable_view =
    __is_base_of(view_base, _Tp) || __has_interface<_Tp>;
template <class _Tp, size_t __n>
inline constexpr bool enable_view<span<_Tp, __n>> = true;
template <class _Ch, class _Tr>
inline constexpr bool enable_view<basic_string_view<_Ch, _Tr>> = true;
template <class _Tp>
concept view = range<_Tp> && movable<_Tp> && enable_view<_Tp>;

template <class _Rng, class _Tp>
concept output_range = range<_Rng> && output_iterator<iterator_t<_Rng>, _Tp>;
template <class _Tp>
concept input_range = range<_Tp> && input_iterator<iterator_t<_Tp>>;
template <class _Tp>
concept forward_range = input_range<_Tp> && forward_iterator<iterator_t<_Tp>>;
template <class _Tp>
concept bidirectional_range =
    forward_range<_Tp> && bidirectional_iterator<iterator_t<_Tp>>;
template <class _Tp>
concept random_access_range =
    bidirectional_range<_Tp> && random_access_iterator<iterator_t<_Tp>>;

// [range.prim.ssize], [range.prim.empty], [range.prim.data], [range.access.cbegin]
struct __ssize {
    template <class _Tp>
        requires requires(_Tp &__t) { ranges::size(__t); }
    constexpr auto operator()(_Tp &&__t) const
    {
        using _Sz = __make_signed(decltype(ranges::size(__t)));
        return static_cast<
            conditional_t<(sizeof(_Sz) < sizeof(ptrdiff_t)), ptrdiff_t, _Sz>>(
            ranges::size(__t));
    }
};
template <class _Tp>
concept __empty_member = requires(_Tp &__t) { bool(__t.empty()); };
template <class _Tp>
concept __empty_by_size = requires(_Tp &__t) { ranges::size(__t); };
struct __empty {
    template <class _Tp>
        requires __empty_member<_Tp> || __empty_by_size<_Tp> ||
                 requires(_Tp &__t) {
                     { ranges::begin(__t) } -> forward_iterator;
                 }
    constexpr bool operator()(_Tp &&__t) const
    {
        if constexpr (__empty_member<_Tp>)
            return bool(__t.empty());
        else if constexpr (__empty_by_size<_Tp>)
            return ranges::size(__t) == 0;
        else
            return bool(ranges::begin(__t) == ranges::end(__t));
    }
};
template <class _Tp>
concept __data_member = __may_borrow<_Tp> && requires(_Tp &__t) {
    requires __is_object_pointer<decltype(__v1::__decayed(__t.data()))>;
};
struct __data {
    template <class _Tp>
        requires __data_member<_Tp> || (__may_borrow<_Tp> &&
                                        requires(_Tp &__t) {
                                            {
                                                ranges::begin(__t)
                                            } -> contiguous_iterator;
                                        })
    constexpr auto operator()(_Tp &&__t) const
    {
        if constexpr (__data_member<_Tp>)
            return __t.data();
        else
            return __v1::__to_address(ranges::begin(__t));
    }
};
template <class _Tp> constexpr auto &__as_const(_Tp &__t) noexcept
{
    return static_cast<const _Tp &>(__t);
}
#define _VXX_CONST_ACCESS(__name)                                              \
    struct __c##__name {                                                       \
        template <class _Tp>                                                   \
            requires __may_borrow<_Tp> && requires(_Tp &__t) {                 \
                ranges::__name(ranges::__as_const(__t));                       \
            }                                                                  \
        constexpr auto operator()(_Tp &&__t) const                             \
        {                                                                      \
            return ranges::__name(ranges::__as_const(__t));                    \
        }                                                                      \
    };
_VXX_CONST_ACCESS(begin)
_VXX_CONST_ACCESS(end)
_VXX_CONST_ACCESS(rbegin)
_VXX_CONST_ACCESS(rend)
inline namespace __objects
{
inline constexpr __ssize ssize{};
inline constexpr __empty empty{};
inline constexpr __data data{};
inline constexpr __cbegin cbegin{};
inline constexpr __cend cend{};
inline constexpr __crbegin crbegin{};
inline constexpr __crend crend{};
} // namespace __objects
_VXX_CONST_ACCESS(data)
#undef _VXX_CONST_ACCESS
inline namespace __objects
{
inline constexpr __cdata cdata{};
}

template <class _Tp>
concept contiguous_range =
    random_access_range<_Tp> && contiguous_iterator<iterator_t<_Tp>> &&
    requires(_Tp &__t) {
        {
            ranges::data(__t)
        } -> __same_as<__add_pointer(range_reference_t<_Tp>)>;
    };
template <class _Tp>
concept common_range =
    range<_Tp> && __is_same(iterator_t<_Tp>, sentinel_t<_Tp>);
template <class _Tp> inline constexpr bool __is_initializer_list = false;
template <class _Tp>
inline constexpr bool __is_initializer_list<initializer_list<_Tp>> = true;
template <class _Tp>
concept viewable_range =
    range<_Tp> && ((view<__remove_cvref(_Tp)> &&
                    constructible_from<__remove_cvref(_Tp), _Tp>) ||
                   (!view<__remove_cvref(_Tp)> &&
                    (__is_lvalue_reference(_Tp) ||
                     (movable<__remove_reference_t(_Tp)> &&
                      !__is_initializer_list<__remove_cvref(_Tp)>))));

// [range.iter.ops]
struct __advance {
    template <input_or_output_iterator _It>
    constexpr void operator()(_It &__i, iter_difference_t<_It> __n) const
    {
        if constexpr (random_access_iterator<_It>) {
            __i += __n;
        } else {
            for (; __n > 0; --__n)
                ++__i;
            if constexpr (bidirectional_iterator<_It>)
                for (; __n < 0; ++__n)
                    --__i;
        }
    }
    template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
    constexpr void operator()(_It &__i, _Sp __last) const
    {
        if constexpr (assignable_from<_It &, _Sp>)
            __i = static_cast<_Sp &&>(__last);
        else if constexpr (sized_sentinel_for<_Sp, _It>)
            (*this)(__i, __last - __i);
        else
            while (__i != __last)
                ++__i;
    }
    template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
    constexpr iter_difference_t<_It>
    operator()(_It &__i, iter_difference_t<_It> __n, _Sp __last) const
    {
        if constexpr (sized_sentinel_for<_Sp, _It>) {
            const iter_difference_t<_It> __most = __last - __i;
            if (__n < 0 ? __n <= __most : __n >= __most) {
                (*this)(__i, __last);
                return __n - __most;
            }
            (*this)(__i, __n);
            return 0;
        } else {
            for (; __n > 0 && __i != __last; --__n)
                ++__i;
            if constexpr (bidirectional_iterator<_It> && same_as<_It, _Sp>)
                for (; __n < 0 && __i != __last; ++__n)
                    --__i;
            return __n;
        }
    }
};
inline namespace __objects
{
inline constexpr __advance advance{};
}
struct __distance {
    template <class _It, sentinel_for<_It> _Sp>
    constexpr iter_difference_t<_It> operator()(_It __first, _Sp __last) const
    {
        if constexpr (sized_sentinel_for<_Sp, _It>) {
            return __last - __first;
        } else {
            iter_difference_t<_It> __n = 0;
            for (; __first != __last; ++__first)
                ++__n;
            return __n;
        }
    }
    template <range _Rng>
    constexpr range_difference_t<_Rng> operator()(_Rng &&__r) const
    {
        if constexpr (sized_range<_Rng>)
            return static_cast<range_difference_t<_Rng>>(ranges::size(__r));
        else
            return (*this)(ranges::begin(__r), ranges::end(__r));
    }
};
struct __next {
    template <input_or_output_iterator _It>
    constexpr _It operator()(_It __i) const
    {
        ++__i;
        return __i;
    }
    template <input_or_output_iterator _It>
    constexpr _It operator()(_It __i, iter_difference_t<_It> __n) const
    {
        ranges::advance(__i, __n);
        return __i;
    }
    template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
    constexpr _It operator()(_It __i, _Sp __last) const
    {
        ranges::advance(__i, __last);
        return __i;
    }
    template <input_or_output_iterator _It, sentinel_for<_It> _Sp>
    constexpr _It operator()(_It __i, iter_difference_t<_It> __n,
                             _Sp __last) const
    {
        ranges::advance(__i, __n, __last);
        return __i;
    }
};
struct __prev {
    template <bidirectional_iterator _It>
    constexpr _It operator()(_It __i) const
    {
        --__i;
        return __i;
    }
    template <bidirectional_iterator _It>
    constexpr _It operator()(_It __i, iter_difference_t<_It> __n) const
    {
        ranges::advance(__i, -__n);
        return __i;
    }
    template <bidirectional_iterator _It>
    constexpr _It operator()(_It __i, iter_difference_t<_It> __n,
                             _It __first) const
    {
        ranges::advance(__i, -__n, __first);
        return __i;
    }
};
inline namespace __objects
{
inline constexpr __distance distance{};
inline constexpr __next next{};
inline constexpr __prev prev{};
} // namespace __objects

// [range.dangling]
struct dangling {
    constexpr dangling() noexcept = default;
    template <class... _Args> constexpr dangling(_Args &&...) noexcept
    {
    }
};
template <range _Rng>
using borrowed_iterator_t =
    conditional_t<borrowed_range<_Rng>, iterator_t<_Rng>, dangling>;

// [algorithms.results], of <algorithm> and <memory>
template <class _It, class _Out> struct in_out_result {
    [[no_unique_address]] _It in;
    [[no_unique_address]] _Out out;
    template <class _I2, class _O2>
        requires convertible_to<const _It &, _I2> &&
                 convertible_to<const _Out &, _O2>
    constexpr operator in_out_result<_I2, _O2>() const &
    {
        return {in, out};
    }
    template <class _I2, class _O2>
        requires convertible_to<_It, _I2> && convertible_to<_Out, _O2>
    constexpr operator in_out_result<_I2, _O2>() &&
    {
        return {static_cast<_It &&>(in), static_cast<_Out &&>(out)};
    }
};

} // namespace ranges
} // namespace __v1
} // namespace std
