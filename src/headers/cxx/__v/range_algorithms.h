// The algorithms of std::ranges [algorithm.syn], [specialized.algorithms]: objects, each with a form for an iterator and its
// end, and one for a range.  What changes the order of elements is done by the algorithm for iterators, with a function
// object that compares the projections.
#pragma once
#include <__v/subrange.h>

namespace std
{
inline namespace __v1
{
namespace ranges
{
template <class _It> using __subrange_of = subrange<_It>;
template <range _Rng>
using __lent_subrange =
    conditional_t<borrowed_range<_Rng>, subrange<iterator_t<_Rng>>, dangling>;

// [algorithms.results]
#define _VXX_CONVERTS(__name, _A2, _B2, ...)                                   \
    constexpr operator __name<_A2, _B2>() const &                              \
    {                                                                          \
        return {__VA_ARGS__};                                                  \
    }
template <class _It, class _Fn> struct in_fun_result {
    [[no_unique_address]] _It in;
    [[no_unique_address]] _Fn fun;
    template <class _I2, class _F2>
        requires convertible_to<const _It &, _I2> &&
                 convertible_to<const _Fn &, _F2>
    _VXX_CONVERTS(in_fun_result, _I2, _F2, in, fun)
};
template <class _I1, class _I2> struct in_in_result {
    [[no_unique_address]] _I1 in1;
    [[no_unique_address]] _I2 in2;
    template <class _A2, class _B2>
        requires convertible_to<const _I1 &, _A2> &&
                 convertible_to<const _I2 &, _B2>
    _VXX_CONVERTS(in_in_result, _A2, _B2, in1, in2)
};
template <class _I1, class _I2, class _Out> struct in_in_out_result {
    [[no_unique_address]] _I1 in1;
    [[no_unique_address]] _I2 in2;
    [[no_unique_address]] _Out out;
    template <class _A2, class _B2, class _C2>
        requires convertible_to<const _I1 &, _A2> &&
                 convertible_to<const _I2 &, _B2> &&
                 convertible_to<const _Out &, _C2>
    constexpr operator in_in_out_result<_A2, _B2, _C2>() const &
    {
        return {in1, in2, out};
    }
};
template <class _It, class _O1, class _O2> struct in_out_out_result {
    [[no_unique_address]] _It in;
    [[no_unique_address]] _O1 out1;
    [[no_unique_address]] _O2 out2;
    template <class _A2, class _B2, class _C2>
        requires convertible_to<const _It &, _A2> &&
                 convertible_to<const _O1 &, _B2> &&
                 convertible_to<const _O2 &, _C2>
    constexpr operator in_out_out_result<_A2, _B2, _C2>() const &
    {
        return {in, out1, out2};
    }
};
template <class _Tp> struct min_max_result {
    [[no_unique_address]] _Tp min;
    [[no_unique_address]] _Tp max;
    template <class _T2>
        requires convertible_to<const _Tp &, _T2>
    constexpr operator min_max_result<_T2>() const &
    {
        return {min, max};
    }
};
template <class _It> struct in_found_result {
    [[no_unique_address]] _It in;
    bool found;
    template <class _I2>
        requires convertible_to<const _It &, _I2>
    constexpr operator in_found_result<_I2>() const &
    {
        return {in, found};
    }
};
#undef _VXX_CONVERTS
template <class _It, class _Fn> using for_each_result = in_fun_result<_It, _Fn>;
template <class _It, class _Fn>
using for_each_n_result = in_fun_result<_It, _Fn>;
template <class _I1, class _I2> using mismatch_result = in_in_result<_I1, _I2>;
template <class _I1, class _I2>
using swap_ranges_result = in_in_result<_I1, _I2>;
#define _VXX_RESULT(__name)                                                    \
    template <class _It, class _Out>                                           \
    using __name##_result = in_out_result<_It, _Out>;
_VXX_RESULT(copy)
_VXX_RESULT(copy_n)
_VXX_RESULT(copy_if)
_VXX_RESULT(copy_backward)
_VXX_RESULT(move)
_VXX_RESULT(move_backward)
_VXX_RESULT(unary_transform)
_VXX_RESULT(replace_copy)
_VXX_RESULT(replace_copy_if)
_VXX_RESULT(remove_copy)
_VXX_RESULT(remove_copy_if)
_VXX_RESULT(unique_copy)
_VXX_RESULT(reverse_copy)
_VXX_RESULT(rotate_copy)
_VXX_RESULT(partial_sort_copy)
_VXX_RESULT(set_difference)
_VXX_RESULT(uninitialized_copy)
_VXX_RESULT(uninitialized_copy_n)
_VXX_RESULT(uninitialized_move)
_VXX_RESULT(uninitialized_move_n)
#undef _VXX_RESULT
#define _VXX_RESULT(__name)                                                    \
    template <class _I1, class _I2, class _Out>                                \
    using __name##_result = in_in_out_result<_I1, _I2, _Out>;
_VXX_RESULT(binary_transform)
_VXX_RESULT(merge)
_VXX_RESULT(set_union)
_VXX_RESULT(set_intersection)
_VXX_RESULT(set_symmetric_difference)
#undef _VXX_RESULT
template <class _It, class _O1, class _O2>
using partition_copy_result = in_out_out_result<_It, _O1, _O2>;
template <class _Tp> using minmax_result = min_max_result<_Tp>;
template <class _It> using minmax_element_result = min_max_result<_It>;
template <class _It> using next_permutation_result = in_found_result<_It>;
template <class _It> using prev_permutation_result = in_found_result<_It>;

// What an algorithm asks of its function for the iterator and the projection: a name for each, to be a macro's argument.
template <class _Fn, class _It, class _Proj>
concept __tests = indirect_unary_predicate<_Fn, projected<_It, _Proj>>;
template <class _Fn, class _It, class _Proj>
concept __changes_by_test = permutable<_It> && __tests<_Fn, _It, _Proj>;
template <class _Fn, class _It, class _Proj>
concept __visits = indirectly_unary_invocable<_Fn, projected<_It, _Proj>>;
template <class _Fn, class _It, class _Proj>
concept __orders = indirect_strict_weak_order<_Fn, projected<_It, _Proj>>;
template <class _Fn, class _It, class _Proj>
concept __sorts = sortable<_It, _Fn, _Proj>;
template <class _Fn, class _It, class _Proj>
concept __pairs = indirect_binary_predicate<_Fn, projected<_It, _Proj>,
                                            projected<_It, _Proj>>;
template <class _Fn, class _It, class _Proj>
concept __unites = permutable<_It> &&
                   indirect_equivalence_relation<_Fn, projected<_It, _Proj>>;
template <class _It> using __bool_for = bool;
template <class _It> using __same_it = _It;
template <class _It> using __nothing_for = void;

// fn(proj(*i))
#define _VXX_ON(__fn, __pr, __i)                                               \
    __builtin_invoke(__fn, __builtin_invoke(__pr, *(__i)))

// the order of projections, for the algorithms for iterators; of ranges::less and no projection there is a better one
template <class _Cmp, class _Proj> struct __by {
    _Cmp &__c;
    _Proj &__j;
    template <class _Tp, class _Up>
    constexpr bool operator()(_Tp &&__t, _Up &&__u) const
    {
        return bool(__builtin_invoke(
            __c, __builtin_invoke(__j, static_cast<_Tp &&>(__t)),
            __builtin_invoke(__j, static_cast<_Up &&>(__u))));
    }
};
template <class _Cmp, class _Proj>
inline constexpr bool __is_plain_order =
    __is_same(_Cmp, less) && __is_same(_Proj, identity);
#define _VXX_ORDERED_CALL(__name, ...)                                         \
    if constexpr (__is_plain_order<_Cmp, _Proj>)                               \
        __v1::__name(__VA_ARGS__);                                             \
    else                                                                       \
        __v1::__name(__VA_ARGS__, __by<_Cmp, _Proj>{__c, __j});

// An algorithm with one function, and a projection: f, l, fn, {} and r, fn, {}.
#define _VXX_BY_TEST(__name, __category, __needs, _Result, _Lent, ...)         \
    struct __##__name {                                                        \
        template <__category##_iterator _It, sentinel_for<_It> _Sp,            \
                  class _Proj = identity, __needs<_It, _Proj> _Fn>             \
        constexpr _Result<_It> operator()(_It __f, _Sp __l, _Fn __p,           \
                                          _Proj __j = {}) const __VA_ARGS__    \
            template <__category##_range _Rng, class _Proj = identity,         \
                      __needs<iterator_t<_Rng>, _Proj> _Fn>                    \
            constexpr _Lent operator()(_Rng &&__r, _Fn __p,                    \
                                       _Proj __j = {}) const                   \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           static_cast<decltype(__p) &&>(__p),                 \
                           static_cast<decltype(__j) &&>(__j));                \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
// ... with an order that has a default: f, l, {}, {} and r, {}, {}
#define _VXX_BY_ORDER(__name, __category, __needs, _Default, _Result, _Lent,   \
                      ...)                                                     \
    struct __##__name {                                                        \
        template <__category##_iterator _It, sentinel_for<_It> _Sp,            \
                  class _Proj = identity, __needs<_It, _Proj> _Cmp = _Default> \
        constexpr _Result<_It> operator()(_It __f, _Sp __l, _Cmp __c = {},     \
                                          _Proj __j = {}) const __VA_ARGS__    \
            template <__category##_range _Rng, class _Proj = identity,         \
                      __needs<iterator_t<_Rng>, _Proj> _Cmp = _Default>        \
            constexpr _Lent operator()(_Rng &&__r, _Cmp __c = {},              \
                                       _Proj __j = {}) const                   \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           static_cast<_Cmp &&>(__c),                          \
                           static_cast<_Proj &&>(__j));                        \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
// ... with a position between: f, m, l, {}, {} and r, m, {}, {}
#define _VXX_BY_ORDER_AT(__name, __category, ...)                              \
    struct __##__name {                                                        \
        template <__category##_iterator _It, sentinel_for<_It> _Sp,            \
                  class _Cmp = less, class _Proj = identity>                   \
            requires sortable<_It, _Cmp, _Proj>                                \
        constexpr _It operator()(_It __f, _It __m, _Sp __s, _Cmp __c = {},     \
                                 _Proj __j = {}) const                         \
        {                                                                      \
            const _It __l = ranges::next(__m, __s);                            \
            __VA_ARGS__                                                        \
            return __l;                                                        \
        }                                                                      \
        template <__category##_range _Rng, class _Cmp = less,                  \
                  class _Proj = identity>                                      \
            requires sortable<iterator_t<_Rng>, _Cmp, _Proj>                   \
        constexpr borrowed_iterator_t<_Rng>                                    \
        operator()(_Rng &&__r, iterator_t<_Rng> __m, _Cmp __c = {},            \
                   _Proj __j = {}) const                                       \
        {                                                                      \
            return (*this)(ranges::begin(__r), __m, ranges::end(__r),          \
                           static_cast<_Cmp &&>(__c),                          \
                           static_cast<_Proj &&>(__j));                        \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
// ... that looks for a value in an order: f, l, v, {}, {} and r, v, {}, {}
#define _VXX_BY_VALUE_IN_ORDER(__name, _Result, _Lent, ...)                    \
    struct __##__name {                                                        \
        template <                                                             \
            forward_iterator _It, sentinel_for<_It> _Sp, class _Tp,            \
            class _Proj = identity,                                            \
            indirect_strict_weak_order<const _Tp *, projected<_It, _Proj>>     \
                _Cmp = less>                                                   \
        constexpr _Result<_It> operator()(_It __f, _Sp __l, const _Tp &__v,    \
                                          _Cmp __c = {},                       \
                                          _Proj __j = {}) const __VA_ARGS__    \
            template <forward_range _Rng, class _Tp, class _Proj = identity,   \
                      indirect_strict_weak_order<                              \
                          const _Tp *, projected<iterator_t<_Rng>, _Proj>>     \
                          _Cmp = less>                                         \
            constexpr _Lent operator()(_Rng &&__r, const _Tp &__v,             \
                                       _Cmp __c = {}, _Proj __j = {}) const    \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r), __v,          \
                           static_cast<_Cmp &&>(__c),                          \
                           static_cast<_Proj &&>(__j));                        \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
// ... of two ranges: f, l, f2, l2, {}, {}, {} and r, r2, {}, {}, {}
template <class _Fn, class _It, class _It2, class _P1, class _P2>
concept __compares = indirectly_comparable<_It, _It2, _Fn, _P1, _P2>;
template <class _Fn, class _It, class _It2, class _P1, class _P2>
concept __orders_both =
    indirect_strict_weak_order<_Fn, projected<_It, _P1>, projected<_It2, _P2>>;
template <class _Fn, class _It, class _It2, class _P1, class _P2>
concept __equates_both = indirect_equivalence_relation<_Fn, projected<_It, _P1>,
                                                       projected<_It2, _P2>>;
#define _VXX_OF_TWO(__name, __category, __needs, _Default, _Result, _Lent,     \
                    ...)                                                       \
    struct __##__name {                                                        \
        template <__category##_iterator _It, sentinel_for<_It> _Sp,            \
                  __category##_iterator _It2, sentinel_for<_It2> _Sp2,         \
                  class _P1 = identity, class _P2 = identity,                  \
                  __needs<_It, _It2, _P1, _P2> _Fn = _Default>                 \
        constexpr _Result operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2,   \
                                     _Fn __c = {}, _P1 __j = {},               \
                                     _P2 __j2 = {}) const __VA_ARGS__          \
            template <__category##_range _Rng, __category##_range _Rng2,       \
                      class _P1 = identity, class _P2 = identity,              \
                      __needs<iterator_t<_Rng>, iterator_t<_Rng2>, _P1, _P2>   \
                          _Fn = _Default>                                      \
            constexpr _Lent operator()(_Rng &&__r, _Rng2 &&__r2, _Fn __c = {}, \
                                       _P1 __j = {}, _P2 __j2 = {}) const      \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           ranges::begin(__r2), ranges::end(__r2),             \
                           static_cast<_Fn &&>(__c), static_cast<_P1 &&>(__j), \
                           static_cast<_P2 &&>(__j2));                         \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
#define _VXX_ASK(__a, __b)                                                     \
    __builtin_invoke(__c, __builtin_invoke(__j, *(__a)),                       \
                     __builtin_invoke(__j2, *(__b)))

// [alg.nonmodifying]
_VXX_BY_TEST(all_of, input, __tests, __bool_for, bool, {
    for (; __f != __l; ++__f)
        if (!_VXX_ON(__p, __j, __f))
            return false;
    return true;
})
_VXX_BY_TEST(any_of, input, __tests, __bool_for, bool, {
    for (; __f != __l; ++__f)
        if (_VXX_ON(__p, __j, __f))
            return true;
    return false;
})
_VXX_BY_TEST(none_of, input, __tests, __bool_for, bool, {
    for (; __f != __l; ++__f)
        if (_VXX_ON(__p, __j, __f))
            return false;
    return true;
})
_VXX_BY_TEST(find_if, input, __tests, __same_it, borrowed_iterator_t<_Rng>, {
    for (; __f != __l; ++__f)
        if (_VXX_ON(__p, __j, __f))
            break;
    return __f;
})
_VXX_BY_TEST(find_if_not, input, __tests, __same_it, borrowed_iterator_t<_Rng>,
             {
                 for (; __f != __l; ++__f)
                     if (!_VXX_ON(__p, __j, __f))
                         break;
                 return __f;
             })
_VXX_BY_TEST(count_if, input, __tests, iter_difference_t,
             range_difference_t<_Rng>, {
                 iter_difference_t<_It> __n = 0;
                 for (; __f != __l; ++__f)
                     if (_VXX_ON(__p, __j, __f))
                         ++__n;
                 return __n;
             })
_VXX_BY_TEST(is_partitioned, input, __tests, __bool_for, bool, {
    for (; __f != __l; ++__f)
        if (!_VXX_ON(__p, __j, __f))
            break;
    for (; __f != __l; ++__f)
        if (_VXX_ON(__p, __j, __f))
            return false;
    return true;
})
_VXX_BY_TEST(partition_point, forward, __tests, __same_it,
             borrowed_iterator_t<_Rng>, {
                 for (auto __n = ranges::distance(__f, __l); __n > 0;) {
                     const auto __half = __n / 2;
                     _It __m = ranges::next(__f, __half);
                     if (_VXX_ON(__p, __j, __m)) {
                         __f = ++__m;
                         __n -= __half + 1;
                     } else {
                         __n = __half;
                     }
                 }
                 return __f;
             })

struct __for_each {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Proj = identity,
              __visits<_It, _Proj> _Fn>
    constexpr for_each_result<_It, _Fn> operator()(_It __f, _Sp __l, _Fn __fn,
                                                   _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            _VXX_ON(__fn, __j, __f);
        return {static_cast<_It &&>(__f), static_cast<_Fn &&>(__fn)};
    }
    template <input_range _Rng, class _Proj = identity,
              __visits<iterator_t<_Rng>, _Proj> _Fn>
    constexpr for_each_result<borrowed_iterator_t<_Rng>, _Fn>
    operator()(_Rng &&__r, _Fn __fn, _Proj __j = {}) const
    {
        auto __f = ranges::begin(__r);
        for (const auto __l = ranges::end(__r); __f != __l; ++__f)
            _VXX_ON(__fn, __j, __f);
        return {static_cast<iterator_t<_Rng> &&>(__f),
                static_cast<_Fn &&>(__fn)};
    }
};
struct __for_each_n {
    template <input_iterator _It, class _Proj = identity,
              __visits<_It, _Proj> _Fn>
    constexpr for_each_n_result<_It, _Fn>
    operator()(_It __f, iter_difference_t<_It> __n, _Fn __fn,
               _Proj __j = {}) const
    {
        for (; __n > 0; (void)--__n, ++__f)
            _VXX_ON(__fn, __j, __f);
        return {static_cast<_It &&>(__f), static_cast<_Fn &&>(__fn)};
    }
};
template <class _It, class _Tp, class _Proj>
concept __finds =
    indirect_binary_predicate<equal_to, projected<_It, _Proj>, const _Tp *>;
struct __find {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              class _Proj = identity>
        requires __finds<_It, _Tp, _Proj>
    constexpr _It operator()(_It __f, _Sp __l, const _Tp &__v,
                             _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (__builtin_invoke(__j, *__f) == __v)
                break;
        return __f;
    }
    template <input_range _Rng, class _Tp, class _Proj = identity>
        requires __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r, const _Tp &__v,
                                                   _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v,
                       static_cast<_Proj &&>(__j));
    }
};
#if __cplusplus > 202002L
// [alg.contains]
struct __contains {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              class _Proj = identity>
        requires __finds<_It, _Tp, _Proj>
    constexpr bool operator()(_It __f, _Sp __l, const _Tp &__v,
                              _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (__builtin_invoke(__j, *__f) == __v)
                return true;
        return false;
    }
    template <input_range _Rng, class _Tp, class _Proj = identity>
        requires __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr bool operator()(_Rng &&__r, const _Tp &__v, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v,
                       static_cast<_Proj &&>(__j));
    }
};
#endif
struct __count {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              class _Proj = identity>
        requires __finds<_It, _Tp, _Proj>
    constexpr iter_difference_t<_It>
    operator()(_It __f, _Sp __l, const _Tp &__v, _Proj __j = {}) const
    {
        iter_difference_t<_It> __n = 0;
        for (; __f != __l; ++__f)
            if (__builtin_invoke(__j, *__f) == __v)
                ++__n;
        return __n;
    }
    template <input_range _Rng, class _Tp, class _Proj = identity>
        requires __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr range_difference_t<_Rng> operator()(_Rng &&__r, const _Tp &__v,
                                                  _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v,
                       static_cast<_Proj &&>(__j));
    }
};
inline namespace __objects
{
inline constexpr __for_each for_each{};
inline constexpr __for_each_n for_each_n{};
inline constexpr __find find{};
#if __cplusplus > 202002L
inline constexpr __contains contains{};
#endif
inline constexpr __count count{};
} // namespace __objects

_VXX_BY_ORDER(adjacent_find, forward, __pairs, equal_to, __same_it,
              borrowed_iterator_t<_Rng>, {
                  if (__f == __l)
                      return __f;
                  for (_It __i = __f; ++__i != __l; __f = __i)
                      if (__builtin_invoke(__c, __builtin_invoke(__j, *__f),
                                           __builtin_invoke(__j, *__i)))
                          return __f;
                  return ++__f;
              })
#define _VXX_INS in_in_result<_It, _It2>
#define _VXX_LENT_INS                                                          \
    in_in_result<borrowed_iterator_t<_Rng>, borrowed_iterator_t<_Rng2>>
_VXX_OF_TWO(mismatch, input, __compares, equal_to, _VXX_INS, _VXX_LENT_INS, {
    for (; __f != __l && __f2 != __l2; (void)++__f, ++__f2)
        if (!_VXX_ASK(__f, __f2))
            break;
    return {static_cast<_It &&>(__f), static_cast<_It2 &&>(__f2)};
})
#undef _VXX_INS
#undef _VXX_LENT_INS
template <class _It, class _Sp>
constexpr subrange<_It> __empty_at_end(_It __f, _Sp __l)
{
    const _It __e = ranges::next(__f, __l);
    return {__e, __e};
}
_VXX_OF_TWO(search, forward, __compares, equal_to, subrange<_It>,
            __lent_subrange<_Rng>, {
                for (;; ++__f) {
                    _It __i = __f;
                    for (_It2 __k = __f2;; (void)++__i, ++__k) {
                        if (__k == __l2)
                            return {__f, __i};
                        if (__i == __l)
                            return {__i, __i};
                        if (!_VXX_ASK(__i, __k))
                            break;
                    }
                }
            })
_VXX_OF_TWO(find_end, forward, __compares, equal_to, subrange<_It>,
            __lent_subrange<_Rng>, {
                subrange<_It> __found = ranges::__empty_at_end(__f, __l);
                if (__f2 == __l2)
                    return __found;
                for (;; ++__f) {
                    _It __i = __f;
                    for (_It2 __k = __f2;; (void)++__i, ++__k) {
                        if (__k == __l2) {
                            __found = {__f, __i};
                            break;
                        }
                        if (__i == __l)
                            return __found;
                        if (!_VXX_ASK(__i, __k))
                            break;
                    }
                }
            })
_VXX_OF_TWO(lexicographical_compare, input, __orders_both, less, bool, bool, {
    for (; __f2 != __l2; (void)++__f, ++__f2) {
        if (__f == __l || _VXX_ASK(__f, __f2))
            return true;
        if (__builtin_invoke(__c, __builtin_invoke(__j2, *__f2),
                             __builtin_invoke(__j, *__f)))
            return false;
    }
    return false;
})
_VXX_OF_TWO(includes, input, __orders_both, less, bool, bool, {
    for (; __f2 != __l2; ++__f) {
        if (__f == __l || __builtin_invoke(__c, __builtin_invoke(__j2, *__f2),
                                           __builtin_invoke(__j, *__f)))
            return false;
        if (!_VXX_ASK(__f, __f2))
            ++__f2;
    }
    return true;
})
_VXX_OF_TWO(is_permutation, forward, __equates_both, equal_to, bool, bool, {
    for (; __f != __l && __f2 != __l2; (void)++__f, ++__f2)
        if (!_VXX_ASK(__f, __f2))
            break;
    if (ranges::distance(__f, __l) != ranges::distance(__f2, __l2))
        return false;
    for (_It __i = __f; __i != __l; ++__i) {
        // (each value is counted once, at its first place)
        _It __k = __f;
        while (__k != __i && !__builtin_invoke(__c, __builtin_invoke(__j, *__k),
                                               __builtin_invoke(__j, *__i)))
            ++__k;
        if (__k != __i)
            continue;
        iter_difference_t<_It> __n = 0;
        for (_It2 __m = __f2; __m != __l2; ++__m)
            if (_VXX_ASK(__i, __m))
                ++__n;
        for (; __k != __l; ++__k)
            if (__builtin_invoke(__c, __builtin_invoke(__j, *__i),
                                 __builtin_invoke(__j, *__k)))
                --__n;
        if (__n != 0)
            return false;
    }
    return true;
})
struct __equal {
    template <input_iterator _It, sentinel_for<_It> _Sp, input_iterator _It2,
              sentinel_for<_It2> _Sp2, class _Fn = equal_to,
              class _P1 = identity, class _P2 = identity>
        requires indirectly_comparable<_It, _It2, _Fn, _P1, _P2>
    constexpr bool operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2,
                              _Fn __c = {}, _P1 __j = {}, _P2 __j2 = {}) const
    {
        if constexpr (sized_sentinel_for<_Sp, _It> &&
                      sized_sentinel_for<_Sp2, _It2>)
            if (__l - __f != __l2 - __f2)
                return false;
        for (; __f != __l && __f2 != __l2; (void)++__f, ++__f2)
            if (!_VXX_ASK(__f, __f2))
                return false;
        return __f == __l && __f2 == __l2;
    }
    template <input_range _Rng, input_range _Rng2, class _Fn = equal_to,
              class _P1 = identity, class _P2 = identity>
        requires indirectly_comparable<iterator_t<_Rng>, iterator_t<_Rng2>, _Fn,
                                       _P1, _P2>
    constexpr bool operator()(_Rng &&__r, _Rng2 &&__r2, _Fn __c = {},
                              _P1 __j = {}, _P2 __j2 = {}) const
    {
        if constexpr (sized_range<_Rng> && sized_range<_Rng2>)
            if (ranges::distance(__r) != ranges::distance(__r2))
                return false;
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2),
                       static_cast<_Fn &&>(__c), static_cast<_P1 &&>(__j),
                       static_cast<_P2 &&>(__j2));
    }
};
// (the second range is read again for each element of the first)
struct __find_first_of {
    template <input_iterator _It, sentinel_for<_It> _Sp, forward_iterator _It2,
              sentinel_for<_It2> _Sp2, class _Fn = equal_to,
              class _P1 = identity, class _P2 = identity>
        requires indirectly_comparable<_It, _It2, _Fn, _P1, _P2>
    constexpr _It operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2,
                             _Fn __c = {}, _P1 __j = {}, _P2 __j2 = {}) const
    {
        for (; __f != __l; ++__f)
            for (_It2 __k = __f2; __k != __l2; ++__k)
                if (_VXX_ASK(__f, __k))
                    return __f;
        return __f;
    }
    template <input_range _Rng, forward_range _Rng2, class _Fn = equal_to,
              class _P1 = identity, class _P2 = identity>
        requires indirectly_comparable<iterator_t<_Rng>, iterator_t<_Rng2>, _Fn,
                                       _P1, _P2>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r, _Rng2 &&__r2,
                                                   _Fn __c = {}, _P1 __j = {},
                                                   _P2 __j2 = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2),
                       static_cast<_Fn &&>(__c), static_cast<_P1 &&>(__j),
                       static_cast<_P2 &&>(__j2));
    }
};
struct __search_n {
    template <forward_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              class _Fn = equal_to, class _Proj = identity>
        requires indirectly_comparable<_It, const _Tp *, _Fn, _Proj>
    constexpr subrange<_It>
    operator()(_It __f, _Sp __l, iter_difference_t<_It> __n, const _Tp &__v,
               _Fn __c = {}, _Proj __j = {}) const
    {
        if (__n <= 0)
            return {__f, __f};
        for (; __f != __l; ++__f) {
            _It __i = __f;
            for (iter_difference_t<_It> __k = 0;
                 __builtin_invoke(__c, __builtin_invoke(__j, *__i), __v);) {
                ++__i;
                if (++__k == __n)
                    return {__f, __i};
                if (__i == __l)
                    return {__i, __i};
            }
            __f = __i;
        }
        return {__f, __f};
    }
    template <forward_range _Rng, class _Tp, class _Fn = equal_to,
              class _Proj = identity>
        requires indirectly_comparable<iterator_t<_Rng>, const _Tp *, _Fn,
                                       _Proj>
    constexpr __lent_subrange<_Rng>
    operator()(_Rng &&__r, range_difference_t<_Rng> __n, const _Tp &__v,
               _Fn __c = {}, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __n, __v,
                       static_cast<_Fn &&>(__c), static_cast<_Proj &&>(__j));
    }
};
inline namespace __objects
{
inline constexpr __equal equal{};
inline constexpr __find_first_of find_first_of{};
inline constexpr __search_n search_n{};
} // namespace __objects

// [alg.copy], [alg.move]: of elements that lie side by side, by the algorithm for pointers
template <class _It, class _Sp, class _Out>
concept __side_by_side =
    contiguous_iterator<_It> && contiguous_iterator<_Out> &&
    sized_sentinel_for<_Sp, _It>;
#define _VXX_COPY(__name, __needs, __value)                                    \
    struct __##__name {                                                        \
        template <input_iterator _It, sentinel_for<_It> _Sp,                   \
                  weakly_incrementable _Out>                                   \
            requires __needs<_It, _Out>                                        \
        constexpr in_out_result<_It, _Out> operator()(_It __f, _Sp __l,        \
                                                      _Out __o) const          \
        {                                                                      \
            if constexpr (__side_by_side<_It, _Sp, _Out>) {                    \
                const auto __n = __l - __f;                                    \
                const auto __p = __v1::__to_address(__f);                      \
                __v1::__name(__p, __p + __n, __v1::__to_address(__o));         \
                return {__f + __n, __o + __n};                                 \
            } else {                                                           \
                for (; __f != __l; (void)++__f, ++__o)                         \
                    *__o = __value(__f);                                       \
                return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};  \
            }                                                                  \
        }                                                                      \
        template <input_range _Rng, weakly_incrementable _Out>                 \
            requires __needs<iterator_t<_Rng>, _Out>                           \
        constexpr in_out_result<borrowed_iterator_t<_Rng>, _Out>               \
        operator()(_Rng &&__r, _Out __o) const                                 \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           static_cast<_Out &&>(__o));                         \
        }                                                                      \
    };                                                                         \
    struct __##__name##_backward {                                             \
        template <bidirectional_iterator _It, sentinel_for<_It> _Sp,           \
                  bidirectional_iterator _Out>                                 \
            requires __needs<_It, _Out>                                        \
        constexpr in_out_result<_It, _Out> operator()(_It __f, _Sp __s,        \
                                                      _Out __o) const          \
        {                                                                      \
            const _It __l = ranges::next(__f, __s);                            \
            for (_It __i = __l; __i != __f;)                                   \
                *--__o = __value(--__i);                                       \
            return {__l, static_cast<_Out &&>(__o)};                           \
        }                                                                      \
        template <bidirectional_range _Rng, bidirectional_iterator _Out>       \
            requires __needs<iterator_t<_Rng>, _Out>                           \
        constexpr in_out_result<borrowed_iterator_t<_Rng>, _Out>               \
        operator()(_Rng &&__r, _Out __o) const                                 \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           static_cast<_Out &&>(__o));                         \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    inline constexpr __##__name##_backward __name##_backward{};                \
    }
_VXX_COPY(copy, indirectly_copyable, *)
_VXX_COPY(move, indirectly_movable, ranges::iter_move)
#undef _VXX_COPY
struct __copy_n {
    template <input_iterator _It, weakly_incrementable _Out>
        requires indirectly_copyable<_It, _Out>
    constexpr copy_n_result<_It, _Out>
    operator()(_It __f, iter_difference_t<_It> __n, _Out __o) const
    {
        if constexpr (random_access_iterator<_It>) {
            return ranges::copy(__f, __f + (__n > 0 ? __n : 0),
                                static_cast<_Out &&>(__o));
        } else {
            for (; __n > 0; (void)--__n, (void)++__f, ++__o)
                *__o = *__f;
            return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
        }
    }
};
// one that copies some of the elements, or others for them, by a test
#define _VXX_COPY_BY_TEST(__name, __loop)                                      \
    struct __##__name {                                                        \
        template <input_iterator _It, sentinel_for<_It> _Sp,                   \
                  weakly_incrementable _Out, class _Proj = identity,           \
                  __tests<_It, _Proj> _Fn>                                     \
            requires indirectly_copyable<_It, _Out>                            \
        constexpr in_out_result<_It, _Out>                                     \
        operator()(_It __f, _Sp __l, _Out __o, _Fn __p, _Proj __j = {}) const  \
        {                                                                      \
            for (; __f != __l; ++__f)                                          \
                if (__loop _VXX_ON(__p, __j, __f)) {                           \
                    *__o = *__f;                                               \
                    ++__o;                                                     \
                }                                                              \
            return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};      \
        }                                                                      \
        template <input_range _Rng, weakly_incrementable _Out,                 \
                  class _Proj = identity,                                      \
                  __tests<iterator_t<_Rng>, _Proj> _Fn>                        \
            requires indirectly_copyable<iterator_t<_Rng>, _Out>               \
        constexpr in_out_result<borrowed_iterator_t<_Rng>, _Out>               \
        operator()(_Rng &&__r, _Out __o, _Fn __p, _Proj __j = {}) const        \
        {                                                                      \
            return (*this)(ranges::begin(__r), ranges::end(__r),               \
                           static_cast<_Out &&>(__o),                          \
                           static_cast<decltype(__p) &&>(__p),                 \
                           static_cast<decltype(__j) &&>(__j));                \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
_VXX_COPY_BY_TEST(copy_if, )
_VXX_COPY_BY_TEST(remove_copy_if, !)
#undef _VXX_COPY_BY_TEST
struct __remove_copy {
    template <input_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out, class _Tp, class _Proj = identity>
        requires indirectly_copyable<_It, _Out> && __finds<_It, _Tp, _Proj>
    constexpr remove_copy_result<_It, _Out>
    operator()(_It __f, _Sp __l, _Out __o, const _Tp &__v, _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (!(__builtin_invoke(__j, *__f) == __v)) {
                *__o = *__f;
                ++__o;
            }
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, weakly_incrementable _Out, class _Tp,
              class _Proj = identity>
        requires indirectly_copyable<iterator_t<_Rng>, _Out> &&
                 __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr remove_copy_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o, const _Tp &__v, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o), __v,
                       static_cast<_Proj &&>(__j));
    }
};
struct __swap_ranges {
    template <input_iterator _It, sentinel_for<_It> _Sp, input_iterator _It2,
              sentinel_for<_It2> _Sp2>
        requires indirectly_swappable<_It, _It2>
    constexpr swap_ranges_result<_It, _It2>
    operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2) const
    {
        for (; __f != __l && __f2 != __l2; (void)++__f, ++__f2)
            ranges::iter_swap(__f, __f2);
        return {static_cast<_It &&>(__f), static_cast<_It2 &&>(__f2)};
    }
    template <input_range _Rng, input_range _Rng2>
        requires indirectly_swappable<iterator_t<_Rng>, iterator_t<_Rng2>>
    constexpr swap_ranges_result<borrowed_iterator_t<_Rng>,
                                 borrowed_iterator_t<_Rng2>>
    operator()(_Rng &&__r, _Rng2 &&__r2) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2));
    }
};

// [alg.transform]
struct __transform {
    template <input_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out, copy_constructible _Fn,
              class _Proj = identity>
        requires indirectly_writable<
            _Out, indirect_result_t<_Fn &, projected<_It, _Proj>>>
    constexpr unary_transform_result<_It, _Out>
    operator()(_It __f, _Sp __l, _Out __o, _Fn __fn, _Proj __j = {}) const
    {
        for (; __f != __l; (void)++__f, ++__o)
            *__o = _VXX_ON(__fn, __j, __f);
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, weakly_incrementable _Out,
              copy_constructible _Fn, class _Proj = identity>
        requires indirectly_writable<
            _Out, indirect_result_t<_Fn &, projected<iterator_t<_Rng>, _Proj>>>
    constexpr unary_transform_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o, _Fn __fn, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o),
                       static_cast<decltype(__fn) &&>(__fn),
                       static_cast<decltype(__j) &&>(__j));
    }
    template <input_iterator _It, sentinel_for<_It> _Sp, input_iterator _It2,
              sentinel_for<_It2> _Sp2, weakly_incrementable _Out,
              copy_constructible _Fn, class _P1 = identity,
              class _P2 = identity>
        requires indirectly_writable<
            _Out,
            indirect_result_t<_Fn &, projected<_It, _P1>, projected<_It2, _P2>>>
    constexpr binary_transform_result<_It, _It2, _Out>
    operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2, _Out __o, _Fn __c,
               _P1 __j = {}, _P2 __j2 = {}) const
    {
        for (; __f != __l && __f2 != __l2; (void)++__f, ++__f2, ++__o)
            *__o = _VXX_ASK(__f, __f2);
        return {static_cast<_It &&>(__f), static_cast<_It2 &&>(__f2),
                static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, input_range _Rng2, weakly_incrementable _Out,
              copy_constructible _Fn, class _P1 = identity,
              class _P2 = identity>
        requires indirectly_writable<
            _Out, indirect_result_t<_Fn &, projected<iterator_t<_Rng>, _P1>,
                                    projected<iterator_t<_Rng2>, _P2>>>
    constexpr binary_transform_result<borrowed_iterator_t<_Rng>,
                                      borrowed_iterator_t<_Rng2>, _Out>
    operator()(_Rng &&__r, _Rng2 &&__r2, _Out __o, _Fn __c, _P1 __j = {},
               _P2 __j2 = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2),
                       static_cast<_Out &&>(__o),
                       static_cast<decltype(__c) &&>(__c),
                       static_cast<decltype(__j) &&>(__j),
                       static_cast<decltype(__j2) &&>(__j2));
    }
};

// [alg.replace]
struct __replace {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp, class _Up,
              class _Proj = identity>
        requires indirectly_writable<_It, const _Up &> &&
                 __finds<_It, _Tp, _Proj>
    constexpr _It operator()(_It __f, _Sp __l, const _Tp &__old, const _Up &__v,
                             _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (__builtin_invoke(__j, *__f) == __old)
                *__f = __v;
        return __f;
    }
    template <input_range _Rng, class _Tp, class _Up, class _Proj = identity>
        requires indirectly_writable<iterator_t<_Rng>, const _Up &> &&
                 __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r, const _Tp &__old,
                                                   const _Up &__v,
                                                   _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __old, __v,
                       static_cast<_Proj &&>(__j));
    }
};
struct __replace_if {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              class _Proj = identity, __tests<_It, _Proj> _Fn>
        requires indirectly_writable<_It, const _Tp &>
    constexpr _It operator()(_It __f, _Sp __l, _Fn __p, const _Tp &__v,
                             _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (_VXX_ON(__p, __j, __f))
                *__f = __v;
        return __f;
    }
    template <input_range _Rng, class _Tp, class _Proj = identity,
              __tests<iterator_t<_Rng>, _Proj> _Fn>
        requires indirectly_writable<iterator_t<_Rng>, const _Tp &>
    constexpr borrowed_iterator_t<_Rng>
    operator()(_Rng &&__r, _Fn __p, const _Tp &__v, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<decltype(__p) &&>(__p), __v,
                       static_cast<decltype(__j) &&>(__j));
    }
};
struct __replace_copy {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp, class _Up,
              output_iterator<const _Up &> _Out, class _Proj = identity>
        requires indirectly_copyable<_It, _Out> && __finds<_It, _Tp, _Proj>
    constexpr replace_copy_result<_It, _Out>
    operator()(_It __f, _Sp __l, _Out __o, const _Tp &__old, const _Up &__v,
               _Proj __j = {}) const
    {
        for (; __f != __l; (void)++__f, ++__o)
            if (__builtin_invoke(__j, *__f) == __old)
                *__o = __v;
            else
                *__o = *__f;
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, class _Tp, class _Up,
              output_iterator<const _Up &> _Out, class _Proj = identity>
        requires indirectly_copyable<iterator_t<_Rng>, _Out> &&
                 __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr replace_copy_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o, const _Tp &__old, const _Up &__v,
               _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o), __old, __v,
                       static_cast<_Proj &&>(__j));
    }
};
struct __replace_copy_if {
    template <input_iterator _It, sentinel_for<_It> _Sp, class _Tp,
              output_iterator<const _Tp &> _Out, class _Proj = identity,
              __tests<_It, _Proj> _Fn>
        requires indirectly_copyable<_It, _Out>
    constexpr replace_copy_if_result<_It, _Out>
    operator()(_It __f, _Sp __l, _Out __o, _Fn __p, const _Tp &__v,
               _Proj __j = {}) const
    {
        for (; __f != __l; (void)++__f, ++__o)
            if (_VXX_ON(__p, __j, __f))
                *__o = __v;
            else
                *__o = *__f;
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, class _Tp, output_iterator<const _Tp &> _Out,
              class _Proj = identity, __tests<iterator_t<_Rng>, _Proj> _Fn>
        requires indirectly_copyable<iterator_t<_Rng>, _Out>
    constexpr replace_copy_if_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o, _Fn __p, const _Tp &__v,
               _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o),
                       static_cast<decltype(__p) &&>(__p), __v,
                       static_cast<decltype(__j) &&>(__j));
    }
};

// [alg.fill], [alg.generate]
struct __fill {
    template <class _Tp, output_iterator<const _Tp &> _Out,
              sentinel_for<_Out> _Sp>
    constexpr _Out operator()(_Out __f, _Sp __l, const _Tp &__v) const
    {
        for (; __f != __l; ++__f)
            *__f = __v;
        return __f;
    }
    template <class _Tp, output_range<const _Tp &> _Rng>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r,
                                                   const _Tp &__v) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v);
    }
};
struct __fill_n {
    template <class _Tp, output_iterator<const _Tp &> _Out>
    constexpr _Out operator()(_Out __f, iter_difference_t<_Out> __n,
                              const _Tp &__v) const
    {
        for (; __n > 0; (void)--__n, ++__f)
            *__f = __v;
        return __f;
    }
};
struct __generate {
    template <input_or_output_iterator _Out, sentinel_for<_Out> _Sp,
              copy_constructible _Fn>
        requires invocable<_Fn &> &&
                 indirectly_writable<_Out, invoke_result_t<_Fn &>>
    constexpr _Out operator()(_Out __f, _Sp __l, _Fn __fn) const
    {
        for (; __f != __l; ++__f)
            *__f = __fn();
        return __f;
    }
    template <class _Rng, copy_constructible _Fn>
        requires invocable<_Fn &> && output_range<_Rng, invoke_result_t<_Fn &>>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r, _Fn __fn) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<decltype(__fn) &&>(__fn));
    }
};
struct __generate_n {
    template <input_or_output_iterator _Out, copy_constructible _Fn>
        requires invocable<_Fn &> &&
                 indirectly_writable<_Out, invoke_result_t<_Fn &>>
    constexpr _Out operator()(_Out __f, iter_difference_t<_Out> __n,
                              _Fn __fn) const
    {
        for (; __n > 0; (void)--__n, ++__f)
            *__f = __fn();
        return __f;
    }
};
inline namespace __objects
{
inline constexpr __copy_n copy_n{};
inline constexpr __remove_copy remove_copy{};
inline constexpr __swap_ranges swap_ranges{};
inline constexpr __transform transform{};
inline constexpr __replace replace{};
inline constexpr __replace_if replace_if{};
inline constexpr __replace_copy replace_copy{};
inline constexpr __replace_copy_if replace_copy_if{};
inline constexpr __fill fill{};
inline constexpr __fill_n fill_n{};
inline constexpr __generate generate{};
inline constexpr __generate_n generate_n{};
} // namespace __objects

// [alg.remove], [alg.unique]
_VXX_BY_TEST(remove_if, forward, __changes_by_test, __subrange_of,
             __lent_subrange<_Rng>, {
                 _It __to = __f;
                 for (; __f != __l; ++__f)
                     if (!_VXX_ON(__p, __j, __f)) {
                         if (__to != __f)
                             *__to = ranges::iter_move(__f);
                         ++__to;
                     }
                 return {__to, __f};
             })
struct __remove {
    template <permutable _It, sentinel_for<_It> _Sp, class _Tp,
              class _Proj = identity>
        requires __finds<_It, _Tp, _Proj>
    constexpr subrange<_It> operator()(_It __f, _Sp __l, const _Tp &__v,
                                       _Proj __j = {}) const
    {
        _It __to = __f;
        for (; __f != __l; ++__f)
            if (!(__builtin_invoke(__j, *__f) == __v)) {
                if (__to != __f)
                    *__to = ranges::iter_move(__f);
                ++__to;
            }
        return {__to, __f};
    }
    template <forward_range _Rng, class _Tp, class _Proj = identity>
        requires permutable<iterator_t<_Rng>> &&
                 __finds<iterator_t<_Rng>, _Tp, _Proj>
    constexpr __lent_subrange<_Rng> operator()(_Rng &&__r, const _Tp &__v,
                                               _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __v,
                       static_cast<_Proj &&>(__j));
    }
};
inline namespace __objects
{
inline constexpr __remove remove{};
}
_VXX_BY_ORDER(unique, forward, __unites, equal_to, __subrange_of,
              __lent_subrange<_Rng>, {
                  __f = ranges::adjacent_find(__f, __l, __c, __j);
                  if (__f == __l)
                      return {__f, __f};
                  _It __to = __f;
                  for (++__f; ++__f != __l;)
                      if (!__builtin_invoke(__c, __builtin_invoke(__j, *__to),
                                            __builtin_invoke(__j, *__f)))
                          *++__to = ranges::iter_move(__f);
                  return {++__to, __f};
              })
// (what was written is compared where it can be read again, and a copy of it where neither can)
struct __unique_copy {
    template <
        input_iterator _It, sentinel_for<_It> _Sp, weakly_incrementable _Out,
        class _Proj = identity,
        indirect_equivalence_relation<projected<_It, _Proj>> _Fn = equal_to>
        requires indirectly_copyable<_It, _Out> &&
                 (forward_iterator<_It> ||
                  (input_iterator<_Out> &&
                   same_as<iter_value_t<_It>, iter_value_t<_Out>>) ||
                  indirectly_copyable_storable<_It, _Out>)
    constexpr unique_copy_result<_It, _Out>
    operator()(_It __f, _Sp __l, _Out __o, _Fn __c = {}, _Proj __j = {}) const
    {
        if (__f == __l)
            return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
        if constexpr (forward_iterator<_It>) {
            _It __last = __f;
            *__o = *__f;
            ++__o;
            while (++__f != __l)
                if (!__builtin_invoke(__c, __builtin_invoke(__j, *__last),
                                      __builtin_invoke(__j, *__f))) {
                    __last = __f;
                    *__o = *__f;
                    ++__o;
                }
        } else {
            iter_value_t<_It> __last(*__f);
            *__o = __last;
            ++__o;
            while (++__f != __l)
                if (!__builtin_invoke(__c, __builtin_invoke(__j, __last),
                                      __builtin_invoke(__j, *__f))) {
                    __last = *__f;
                    *__o = __last;
                    ++__o;
                }
        }
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__o)};
    }
    template <input_range _Rng, weakly_incrementable _Out,
              class _Proj = identity,
              indirect_equivalence_relation<projected<iterator_t<_Rng>, _Proj>>
                  _Fn = equal_to>
        requires indirectly_copyable<iterator_t<_Rng>, _Out> &&
                 (forward_range<_Rng> ||
                  (input_iterator<_Out> &&
                   same_as<range_value_t<_Rng>, iter_value_t<_Out>>) ||
                  indirectly_copyable_storable<iterator_t<_Rng>, _Out>)
    constexpr unique_copy_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o, _Fn __c = {}, _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o), static_cast<_Fn &&>(__c),
                       static_cast<_Proj &&>(__j));
    }
};

// [alg.reverse], [alg.rotate], [alg.random.sample], [alg.random.shuffle]
struct __reverse {
    template <bidirectional_iterator _It, sentinel_for<_It> _Sp>
        requires permutable<_It>
    constexpr _It operator()(_It __f, _Sp __s) const
    {
        const _It __e = ranges::next(__f, __s);
        for (_It __l = __e; __f != __l && __f != --__l; ++__f)
            ranges::iter_swap(__f, __l);
        return __e;
    }
    template <bidirectional_range _Rng>
        requires permutable<iterator_t<_Rng>>
    constexpr borrowed_iterator_t<_Rng> operator()(_Rng &&__r) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r));
    }
};
struct __reverse_copy {
    template <bidirectional_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out>
        requires indirectly_copyable<_It, _Out>
    constexpr reverse_copy_result<_It, _Out> operator()(_It __f, _Sp __s,
                                                        _Out __o) const
    {
        const _It __e = ranges::next(__f, __s);
        for (_It __l = __e; __f != __l; ++__o)
            *__o = *--__l;
        return {__e, static_cast<_Out &&>(__o)};
    }
    template <bidirectional_range _Rng, weakly_incrementable _Out>
        requires indirectly_copyable<iterator_t<_Rng>, _Out>
    constexpr reverse_copy_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Out __o) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o));
    }
};
struct __rotate {
    template <permutable _It, sentinel_for<_It> _Sp>
    constexpr subrange<_It> operator()(_It __f, _It __m, _Sp __s) const
    {
        const _It __l = ranges::next(__m, __s);
        return {__v1::rotate(__f, __m, __l), __l};
    }
    template <forward_range _Rng>
        requires permutable<iterator_t<_Rng>>
    constexpr __lent_subrange<_Rng> operator()(_Rng &&__r,
                                               iterator_t<_Rng> __m) const
    {
        return (*this)(ranges::begin(__r), __m, ranges::end(__r));
    }
};
struct __rotate_copy {
    template <forward_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out>
        requires indirectly_copyable<_It, _Out>
    constexpr rotate_copy_result<_It, _Out> operator()(_It __f, _It __m,
                                                       _Sp __l, _Out __o) const
    {
        auto __first = ranges::copy(__m, __l, static_cast<_Out &&>(__o));
        auto __second =
            ranges::copy(__f, __m, static_cast<_Out &&>(__first.out));
        return {static_cast<_It &&>(__first.in),
                static_cast<_Out &&>(__second.out)};
    }
    template <forward_range _Rng, weakly_incrementable _Out>
        requires indirectly_copyable<iterator_t<_Rng>, _Out>
    constexpr rotate_copy_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, iterator_t<_Rng> __m, _Out __o) const
    {
        return (*this)(ranges::begin(__r), __m, ranges::end(__r),
                       static_cast<_Out &&>(__o));
    }
};
template <class _Gen>
concept __random_bits = invocable<_Gen &> &&
                        unsigned_integral<invoke_result_t<_Gen &>> && requires {
                            { _Gen::min() } -> same_as<invoke_result_t<_Gen &>>;
                            { _Gen::max() } -> same_as<invoke_result_t<_Gen &>>;
                        };
struct __shuffle {
    template <random_access_iterator _It, sentinel_for<_It> _Sp, class _Gen>
        requires permutable<_It> && __random_bits<__remove_reference_t(_Gen)>
    _It operator()(_It __f, _Sp __s, _Gen &&__g) const
    {
        const _It __l = ranges::next(__f, __s);
        __v1::shuffle(__f, __l, __g);
        return __l;
    }
    template <random_access_range _Rng, class _Gen>
        requires permutable<iterator_t<_Rng>> &&
                 __random_bits<__remove_reference_t(_Gen)>
    borrowed_iterator_t<_Rng> operator()(_Rng &&__r, _Gen &&__g) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r), __g);
    }
};
struct __sample {
    template <input_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out, class _Gen>
        requires(forward_iterator<_It> || random_access_iterator<_Out>) &&
                indirectly_copyable<_It, _Out> &&
                __random_bits<__remove_reference_t(_Gen)>
    _Out operator()(_It __f, _Sp __l, _Out __o, iter_difference_t<_It> __n,
                    _Gen &&__g) const
    {
        if constexpr (forward_iterator<_It>) {
            auto __left = ranges::distance(__f, __l);
            for (; __n > 0 && __left > 0; (void)++__f, --__left)
                if (__v1::__random_below(__g, __left) < __n) {
                    *__o = *__f;
                    ++__o;
                    --__n;
                }
            return __o;
        } else {
            iter_difference_t<_It> __k = 0;
            for (; __k < __n && __f != __l; (void)++__k, ++__f)
                __o[static_cast<iter_difference_t<_Out>>(__k)] = *__f;
            if (__k < __n)
                return __o + static_cast<iter_difference_t<_Out>>(__k);
            for (; __f != __l; (void)++__f, ++__k) {
                const auto __at = __v1::__random_below(__g, __k + 1);
                if (__at < __n)
                    __o[static_cast<iter_difference_t<_Out>>(__at)] = *__f;
            }
            return __o + static_cast<iter_difference_t<_Out>>(__n);
        }
    }
    template <input_range _Rng, weakly_incrementable _Out, class _Gen>
        requires(forward_range<_Rng> || random_access_iterator<_Out>) &&
                indirectly_copyable<iterator_t<_Rng>, _Out> &&
                __random_bits<__remove_reference_t(_Gen)>
    _Out operator()(_Rng &&__r, _Out __o, range_difference_t<_Rng> __n,
                    _Gen &&__g) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__o), __n, __g);
    }
};
inline namespace __objects
{
inline constexpr __unique_copy unique_copy{};
inline constexpr __reverse reverse{};
inline constexpr __reverse_copy reverse_copy{};
inline constexpr __rotate rotate{};
inline constexpr __rotate_copy rotate_copy{};
inline constexpr __shuffle shuffle{};
inline constexpr __sample sample{};
} // namespace __objects

// [alg.partitions]
_VXX_BY_TEST(partition, forward, __changes_by_test, __subrange_of,
             __lent_subrange<_Rng>, {
                 for (; __f != __l; ++__f)
                     if (!_VXX_ON(__p, __j, __f))
                         break;
                 if (__f == __l)
                     return {__f, __f};
                 _It __i = __f;
                 while (++__i != __l)
                     if (_VXX_ON(__p, __j, __i)) {
                         ranges::iter_swap(__f, __i);
                         ++__f;
                     }
                 return {__f, __i};
             })
template <class _Fn, class _Proj> struct __test_by {
    _Fn &__p;
    _Proj &__j;
    template <class _Tp> constexpr bool operator()(_Tp &&__t) const
    {
        return bool(__builtin_invoke(
            __p, __builtin_invoke(__j, static_cast<_Tp &&>(__t))));
    }
};
_VXX_BY_TEST(stable_partition, bidirectional, __changes_by_test, __subrange_of,
             __lent_subrange<_Rng>, {
                 const _It __e = ranges::next(__f, __l);
                 return {__v1::stable_partition(
                             __f, __e, __test_by<_Fn, _Proj>{__p, __j}),
                         __e};
             })
struct __partition_copy {
    template <input_iterator _It, sentinel_for<_It> _Sp,
              weakly_incrementable _Out, weakly_incrementable _Out2,
              class _Proj = identity, __tests<_It, _Proj> _Fn>
        requires indirectly_copyable<_It, _Out> &&
                 indirectly_copyable<_It, _Out2>
    constexpr partition_copy_result<_It, _Out, _Out2>
    operator()(_It __f, _Sp __l, _Out __yes, _Out2 __no, _Fn __p,
               _Proj __j = {}) const
    {
        for (; __f != __l; ++__f)
            if (_VXX_ON(__p, __j, __f)) {
                *__yes = *__f;
                ++__yes;
            } else {
                *__no = *__f;
                ++__no;
            }
        return {static_cast<_It &&>(__f), static_cast<_Out &&>(__yes),
                static_cast<_Out2 &&>(__no)};
    }
    template <input_range _Rng, weakly_incrementable _Out,
              weakly_incrementable _Out2, class _Proj = identity,
              __tests<iterator_t<_Rng>, _Proj> _Fn>
        requires indirectly_copyable<iterator_t<_Rng>, _Out> &&
                 indirectly_copyable<iterator_t<_Rng>, _Out2>
    constexpr partition_copy_result<borrowed_iterator_t<_Rng>, _Out, _Out2>
    operator()(_Rng &&__r, _Out __yes, _Out2 __no, _Fn __p,
               _Proj __j = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       static_cast<_Out &&>(__yes), static_cast<_Out2 &&>(__no),
                       static_cast<decltype(__p) &&>(__p),
                       static_cast<decltype(__j) &&>(__j));
    }
};
inline namespace __objects
{
inline constexpr __partition_copy partition_copy{};
}

// [alg.sort], [alg.heap.operations]
#define _VXX_SORTER(__name)                                                    \
    _VXX_BY_ORDER(__name, random_access, __sorts, less, __same_it,             \
                  borrowed_iterator_t<_Rng>, {                                 \
                      const _It __e = ranges::next(__f, __l);                  \
                      _VXX_ORDERED_CALL(__name, __f, __e)                      \
                      return __e;                                              \
                  })
_VXX_SORTER(sort)
_VXX_SORTER(stable_sort)
_VXX_SORTER(make_heap)
_VXX_SORTER(push_heap)
_VXX_SORTER(pop_heap)
_VXX_SORTER(sort_heap)
#undef _VXX_SORTER
_VXX_BY_ORDER_AT(partial_sort, random_access,
                 _VXX_ORDERED_CALL(partial_sort, __f, __m, __l))
_VXX_BY_ORDER_AT(nth_element, random_access,
                 _VXX_ORDERED_CALL(nth_element, __f, __m, __l))
_VXX_BY_ORDER_AT(inplace_merge, bidirectional,
                 _VXX_ORDERED_CALL(inplace_merge, __f, __m, __l))
_VXX_BY_ORDER(is_sorted_until, forward, __orders, less, __same_it,
              borrowed_iterator_t<_Rng>, {
                  if (__f == __l)
                      return __f;
                  for (_It __i = __f; ++__i != __l; __f = __i)
                      if (__builtin_invoke(__c, __builtin_invoke(__j, *__i),
                                           __builtin_invoke(__j, *__f)))
                          return __i;
                  return ++__f;
              })
_VXX_BY_ORDER(is_sorted, forward, __orders, less, __bool_for, bool,
              { return ranges::is_sorted_until(__f, __l, __c, __j) == __l; })
_VXX_BY_ORDER(is_heap_until, random_access, __orders, less, __same_it,
              borrowed_iterator_t<_Rng>, {
                  const auto __n = ranges::distance(__f, __l);
                  iter_difference_t<_It> __i = 1;
                  for (; __i < __n; ++__i)
                      if (__builtin_invoke(
                              __c, __builtin_invoke(__j, __f[(__i - 1) / 2]),
                              __builtin_invoke(__j, __f[__i])))
                          break;
                  return __f + (__i < __n ? __i : __n);
              })
_VXX_BY_ORDER(is_heap, random_access, __orders, less, __bool_for, bool,
              { return ranges::is_heap_until(__f, __l, __c, __j) == __l; })
struct __partial_sort_copy {
    template <input_iterator _It, sentinel_for<_It> _Sp,
              random_access_iterator _It2, sentinel_for<_It2> _Sp2,
              class _Cmp = less, class _P1 = identity, class _P2 = identity>
        requires indirectly_copyable<_It, _It2> && sortable<_It2, _Cmp, _P2> &&
                 indirect_strict_weak_order<_Cmp, projected<_It, _P1>,
                                            projected<_It2, _P2>>
    constexpr partial_sort_copy_result<_It, _It2>
    operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2, _Cmp __c = {},
               _P1 __j = {}, _P2 __j2 = {}) const
    {
        _It2 __e = __f2;
        for (; __f != __l && __e != __l2; (void)++__f, ++__e)
            *__e = *__f;
        const __by<_Cmp, _P2> __lt{__c, __j2};
        __v1::make_heap(__f2, __e, __lt);
        if (__f2 != __e)
            for (; __f != __l; ++__f)
                if (_VXX_ASK(__f, __f2)) {
                    __v1::pop_heap(__f2, __e, __lt);
                    *(__e - 1) = *__f;
                    __v1::push_heap(__f2, __e, __lt);
                }
        __v1::sort_heap(__f2, __e, __lt);
        return {ranges::next(static_cast<_It &&>(__f), __l), __e};
    }
    template <input_range _Rng, random_access_range _Rng2, class _Cmp = less,
              class _P1 = identity, class _P2 = identity>
        requires indirectly_copyable<iterator_t<_Rng>, iterator_t<_Rng2>> &&
                 sortable<iterator_t<_Rng2>, _Cmp, _P2> &&
                 indirect_strict_weak_order<_Cmp,
                                            projected<iterator_t<_Rng>, _P1>,
                                            projected<iterator_t<_Rng2>, _P2>>
    constexpr partial_sort_copy_result<borrowed_iterator_t<_Rng>,
                                       borrowed_iterator_t<_Rng2>>
    operator()(_Rng &&__r, _Rng2 &&__r2, _Cmp __c = {}, _P1 __j = {},
               _P2 __j2 = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2),
                       static_cast<_Cmp &&>(__c), static_cast<_P1 &&>(__j),
                       static_cast<_P2 &&>(__j2));
    }
};
inline namespace __objects
{
inline constexpr __partial_sort_copy partial_sort_copy{};
}

// [alg.binary.search]
_VXX_BY_VALUE_IN_ORDER(lower_bound, __same_it, borrowed_iterator_t<_Rng>, {
    for (auto __n = ranges::distance(__f, __l); __n > 0;) {
        const auto __half = __n / 2;
        _It __m = ranges::next(__f, __half);
        if (__builtin_invoke(__c, __builtin_invoke(__j, *__m), __v)) {
            __f = ++__m;
            __n -= __half + 1;
        } else {
            __n = __half;
        }
    }
    return __f;
})
_VXX_BY_VALUE_IN_ORDER(upper_bound, __same_it, borrowed_iterator_t<_Rng>, {
    for (auto __n = ranges::distance(__f, __l); __n > 0;) {
        const auto __half = __n / 2;
        _It __m = ranges::next(__f, __half);
        if (__builtin_invoke(__c, __v, __builtin_invoke(__j, *__m))) {
            __n = __half;
        } else {
            __f = ++__m;
            __n -= __half + 1;
        }
    }
    return __f;
})
_VXX_BY_VALUE_IN_ORDER(equal_range, __subrange_of, __lent_subrange<_Rng>, {
    const _It __low = ranges::lower_bound(__f, __l, __v, __c, __j);
    return {__low, ranges::upper_bound(__low, __l, __v, __c, __j)};
})
_VXX_BY_VALUE_IN_ORDER(binary_search, __bool_for, bool, {
    __f = ranges::lower_bound(__f, __l, __v, __c, __j);
    return __f != __l &&
           !__builtin_invoke(__c, __v, __builtin_invoke(__j, *__f));
})

// [alg.merge], [alg.set.operations]
#define _VXX_MERGE(__name, ...)                                                \
    struct __##__name {                                                        \
        template <input_iterator _It, sentinel_for<_It> _Sp,                   \
                  input_iterator _It2, sentinel_for<_It2> _Sp2,                \
                  weakly_incrementable _Out, class _Cmp = less,                \
                  class _P1 = identity, class _P2 = identity>                  \
            requires mergeable<_It, _It2, _Out, _Cmp, _P1, _P2>                \
        constexpr in_in_out_result<_It, _It2, _Out>                            \
        operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2, _Out __o,           \
                   _Cmp __c = {}, _P1 __j = {},                                \
                   _P2 __j2 = {}) const __VA_ARGS__                            \
            template <input_range _Rng, input_range _Rng2,                     \
                      weakly_incrementable _Out, class _Cmp = less,            \
                      class _P1 = identity, class _P2 = identity>              \
            requires mergeable<iterator_t<_Rng>, iterator_t<_Rng2>, _Out,      \
                               _Cmp, _P1, _P2>                                 \
        constexpr in_in_out_result<borrowed_iterator_t<_Rng>,                  \
                                   borrowed_iterator_t<_Rng2>, _Out>           \
        operator()(_Rng &&__r, _Rng2 &&__r2, _Out __o, _Cmp __c = {},          \
                   _P1 __j = {}, _P2 __j2 = {}) const                          \
        {                                                                      \
            return (*this)(                                                    \
                ranges::begin(__r), ranges::end(__r), ranges::begin(__r2),     \
                ranges::end(__r2), static_cast<_Out &&>(__o),                  \
                static_cast<_Cmp &&>(__c), static_cast<_P1 &&>(__j),           \
                static_cast<_P2 &&>(__j2));                                    \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
#define _VXX_ASK_BACK(__a, __b)                                                \
    __builtin_invoke(__c, __builtin_invoke(__j2, *(__b)),                      \
                     __builtin_invoke(__j, *(__a)))
// what is left of both
#define _VXX_REST                                                              \
    {                                                                          \
        auto __x = ranges::copy(static_cast<_It &&>(__f), __l,                 \
                                static_cast<_Out &&>(__o));                    \
        auto __y = ranges::copy(static_cast<_It2 &&>(__f2), __l2,              \
                                static_cast<_Out &&>(__x.out));                \
        return {static_cast<_It &&>(__x.in), static_cast<_It2 &&>(__y.in),     \
                static_cast<_Out &&>(__y.out)};                                \
    }
_VXX_MERGE(merge, {
    for (; __f != __l && __f2 != __l2; ++__o)
        if (_VXX_ASK_BACK(__f, __f2)) {
            *__o = *__f2;
            ++__f2;
        } else {
            *__o = *__f;
            ++__f;
        }
    _VXX_REST
})
_VXX_MERGE(set_union, {
    for (; __f != __l && __f2 != __l2; ++__o)
        if (_VXX_ASK_BACK(__f, __f2)) {
            *__o = *__f2;
            ++__f2;
        } else {
            *__o = *__f;
            if (!_VXX_ASK(__f, __f2))
                ++__f2;
            ++__f;
        }
    _VXX_REST
})
_VXX_MERGE(set_symmetric_difference, {
    while (__f != __l && __f2 != __l2)
        if (_VXX_ASK(__f, __f2)) {
            *__o = *__f;
            ++__o;
            ++__f;
        } else if (_VXX_ASK_BACK(__f, __f2)) {
            *__o = *__f2;
            ++__o;
            ++__f2;
        } else {
            ++__f;
            ++__f2;
        }
    _VXX_REST
})
_VXX_MERGE(set_intersection, {
    while (__f != __l && __f2 != __l2)
        if (_VXX_ASK(__f, __f2)) {
            ++__f;
        } else {
            if (!_VXX_ASK_BACK(__f, __f2)) {
                *__o = *__f;
                ++__o;
                ++__f;
            }
            ++__f2;
        }
    return {ranges::next(static_cast<_It &&>(__f), __l),
            ranges::next(static_cast<_It2 &&>(__f2), __l2),
            static_cast<_Out &&>(__o)};
})
struct __set_difference {
    template <input_iterator _It, sentinel_for<_It> _Sp, input_iterator _It2,
              sentinel_for<_It2> _Sp2, weakly_incrementable _Out,
              class _Cmp = less, class _P1 = identity, class _P2 = identity>
        requires mergeable<_It, _It2, _Out, _Cmp, _P1, _P2>
    constexpr set_difference_result<_It, _Out>
    operator()(_It __f, _Sp __l, _It2 __f2, _Sp2 __l2, _Out __o, _Cmp __c = {},
               _P1 __j = {}, _P2 __j2 = {}) const
    {
        while (__f != __l && __f2 != __l2)
            if (_VXX_ASK(__f, __f2)) {
                *__o = *__f;
                ++__o;
                ++__f;
            } else {
                if (!_VXX_ASK_BACK(__f, __f2))
                    ++__f;
                ++__f2;
            }
        return ranges::copy(static_cast<_It &&>(__f), __l,
                            static_cast<_Out &&>(__o));
    }
    template <input_range _Rng, input_range _Rng2, weakly_incrementable _Out,
              class _Cmp = less, class _P1 = identity, class _P2 = identity>
        requires mergeable<iterator_t<_Rng>, iterator_t<_Rng2>, _Out, _Cmp, _P1,
                           _P2>
    constexpr set_difference_result<borrowed_iterator_t<_Rng>, _Out>
    operator()(_Rng &&__r, _Rng2 &&__r2, _Out __o, _Cmp __c = {}, _P1 __j = {},
               _P2 __j2 = {}) const
    {
        return (*this)(ranges::begin(__r), ranges::end(__r),
                       ranges::begin(__r2), ranges::end(__r2),
                       static_cast<_Out &&>(__o), static_cast<_Cmp &&>(__c),
                       static_cast<_P1 &&>(__j), static_cast<_P2 &&>(__j2));
    }
};
inline namespace __objects
{
inline constexpr __set_difference set_difference{};
}
#undef _VXX_MERGE
#undef _VXX_REST
#undef _VXX_ASK_BACK

// [alg.min.max]
_VXX_BY_ORDER(min_element, forward, __orders, less, __same_it,
              borrowed_iterator_t<_Rng>, {
                  _It __best = __f;
                  if (__f != __l)
                      while (++__f != __l)
                          if (__builtin_invoke(__c, __builtin_invoke(__j, *__f),
                                               __builtin_invoke(__j, *__best)))
                              __best = __f;
                  return __best;
              })
_VXX_BY_ORDER(max_element, forward, __orders, less, __same_it,
              borrowed_iterator_t<_Rng>, {
                  _It __best = __f;
                  if (__f != __l)
                      while (++__f != __l)
                          if (__builtin_invoke(__c,
                                               __builtin_invoke(__j, *__best),
                                               __builtin_invoke(__j, *__f)))
                              __best = __f;
                  return __best;
              })
_VXX_BY_ORDER(minmax_element, forward, __orders, less, min_max_result,
              min_max_result<borrowed_iterator_t<_Rng>>, {
                  const auto __pr = __v1::minmax_element(
                      __f, ranges::next(__f, __l), __by<_Cmp, _Proj>{__c, __j});
                  return {__pr.first, __pr.second};
              })
// of two values, of a list, and of a range
#define _VXX_BEST(__name, __a_wins, __x_wins)                                  \
    struct __##__name {                                                        \
        template <class _Tp, class _Proj = identity,                           \
                  __orders<const _Tp *, _Proj> _Cmp = less>                    \
        constexpr const _Tp &operator()(const _Tp &__a, const _Tp &__b,        \
                                        _Cmp __c = {}, _Proj __j = {}) const   \
        {                                                                      \
            return __wins(__b, __a, __c, __j) ? __b : __a;                     \
        }                                                                      \
        template <copyable _Tp, class _Proj = identity,                        \
                  __orders<const _Tp *, _Proj> _Cmp = less>                    \
        constexpr _Tp operator()(initializer_list<_Tp> __r, _Cmp __c = {},     \
                                 _Proj __j = {}) const                         \
        {                                                                      \
            return *ranges::__name##_element(__r.begin(), __r.end(), __c,      \
                                             __j);                             \
        }                                                                      \
        template <input_range _Rng, class _Proj = identity,                    \
                  __orders<iterator_t<_Rng>, _Proj> _Cmp = less>               \
            requires indirectly_copyable_storable<iterator_t<_Rng>,            \
                                                  range_value_t<_Rng> *>       \
        constexpr range_value_t<_Rng> operator()(_Rng &&__r, _Cmp __c = {},    \
                                                 _Proj __j = {}) const         \
        {                                                                      \
            auto __f = ranges::begin(__r);                                     \
            const auto __l = ranges::end(__r);                                 \
            range_value_t<_Rng> __best(*__f);                                  \
            while (++__f != __l)                                               \
                if (__wins(*__f, __best, __c, __j))                            \
                    __best = *__f;                                             \
            return __best;                                                     \
        }                                                                      \
                                                                               \
      private:                                                                 \
        template <class _Tp, class _Up, class _Cmp, class _Proj>               \
        static constexpr bool __wins(_Tp &&__a, _Up &&__x, _Cmp &__c,          \
                                     _Proj &__j)                               \
        {                                                                      \
            return bool(__builtin_invoke(__c, __builtin_invoke(__j, __a_wins), \
                                         __builtin_invoke(__j, __x_wins)));    \
        }                                                                      \
    };                                                                         \
    inline namespace __objects                                                 \
    {                                                                          \
    inline constexpr __##__name __name{};                                      \
    }
_VXX_BEST(min, static_cast<_Tp &&>(__a), static_cast<_Up &&>(__x))
_VXX_BEST(max, static_cast<_Up &&>(__x), static_cast<_Tp &&>(__a))
#undef _VXX_BEST
struct __minmax {
    template <class _Tp, class _Proj = identity,
              __orders<const _Tp *, _Proj> _Cmp = less>
    constexpr min_max_result<const _Tp &>
    operator()(const _Tp &__a, const _Tp &__b, _Cmp __c = {},
               _Proj __j = {}) const
    {
        if (__builtin_invoke(__c, __builtin_invoke(__j, __b),
                             __builtin_invoke(__j, __a)))
            return {__b, __a};
        return {__a, __b};
    }
    template <copyable _Tp, class _Proj = identity,
              __orders<const _Tp *, _Proj> _Cmp = less>
    constexpr min_max_result<_Tp>
    operator()(initializer_list<_Tp> __r, _Cmp __c = {}, _Proj __j = {}) const
    {
        const auto __e =
            ranges::minmax_element(__r.begin(), __r.end(), __c, __j);
        return {*__e.min, *__e.max};
    }
    template <input_range _Rng, class _Proj = identity,
              __orders<iterator_t<_Rng>, _Proj> _Cmp = less>
        requires indirectly_copyable_storable<iterator_t<_Rng>,
                                              range_value_t<_Rng> *>
    constexpr min_max_result<range_value_t<_Rng>>
    operator()(_Rng &&__r, _Cmp __c = {}, _Proj __j = {}) const
    {
        auto __f = ranges::begin(__r);
        const auto __l = ranges::end(__r);
        range_value_t<_Rng> __low(*__f), __high(__low);
        while (++__f != __l) {
            if (__builtin_invoke(__c, __builtin_invoke(__j, *__f),
                                 __builtin_invoke(__j, __low)))
                __low = *__f;
            else if (!__builtin_invoke(__c, __builtin_invoke(__j, *__f),
                                       __builtin_invoke(__j, __high)))
                __high = *__f;
        }
        return {static_cast<range_value_t<_Rng> &&>(__low),
                static_cast<range_value_t<_Rng> &&>(__high)};
    }
};
struct __clamp {
    template <class _Tp, class _Proj = identity,
              __orders<const _Tp *, _Proj> _Cmp = less>
    constexpr const _Tp &operator()(const _Tp &__v, const _Tp &__low,
                                    const _Tp &__high, _Cmp __c = {},
                                    _Proj __j = {}) const
    {
        if (__builtin_invoke(__c, __builtin_invoke(__j, __v),
                             __builtin_invoke(__j, __low)))
            return __low;
        return __builtin_invoke(__c, __builtin_invoke(__j, __high),
                                __builtin_invoke(__j, __v))
                   ? __high
                   : __v;
    }
};
inline namespace __objects
{
inline constexpr __minmax minmax{};
inline constexpr __clamp clamp{};
} // namespace __objects

// [alg.permutation.generators]
#define _VXX_PERMUTATION(__name)                                               \
    _VXX_BY_ORDER(                                                             \
        __name, bidirectional, __sorts, less, in_found_result,                 \
        in_found_result<borrowed_iterator_t<_Rng>>, {                          \
            const _It __e = ranges::next(__f, __l);                            \
            return {__e, __v1::__name(__f, __e, __by<_Cmp, _Proj>{__c, __j})}; \
        })
_VXX_PERMUTATION(next_permutation)
_VXX_PERMUTATION(prev_permutation)
#undef _VXX_PERMUTATION

#undef _VXX_ON
#undef _VXX_ASK
#undef _VXX_ORDERED_CALL
#undef _VXX_BY_TEST
#undef _VXX_BY_ORDER
#undef _VXX_BY_ORDER_AT
#undef _VXX_BY_VALUE_IN_ORDER
#undef _VXX_OF_TWO

} // namespace ranges
} // namespace __v1
} // namespace std
