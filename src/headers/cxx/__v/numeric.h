// <numeric> [numeric.ops.overview].
#pragma once
#include <__v/iterator.h>

namespace std
{
inline namespace __v1
{

template <class _It, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp accumulate(_It __f, _It __l, _Tp __v)
{
    for (; __f != __l; ++__f)
        __v = static_cast<_Tp &&>(__v) + *__f;
    return __v;
}
template <class _It, class _Tp, class _Fn>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp accumulate(_It __f, _It __l, _Tp __v,
                                              _Fn __fn)
{
    for (; __f != __l; ++__f)
        __v = __fn(static_cast<_Tp &&>(__v), *__f);
    return __v;
}
template <class _It, class _Tp, class _Fn>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp reduce(_It __f, _It __l, _Tp __v, _Fn __fn)
{
    return __v1::accumulate(__f, __l, static_cast<_Tp &&>(__v), __fn);
}
template <class _It, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp reduce(_It __f, _It __l, _Tp __v)
{
    return __v1::accumulate(__f, __l, static_cast<_Tp &&>(__v));
}
template <class _It>
[[nodiscard]] _VXX_CONSTEXPR20 __value_of<_It> reduce(_It __f, _It __l)
{
    return __v1::accumulate(__f, __l, __value_of<_It>());
}
template <class _It, class _It2, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp inner_product(_It __f, _It __l, _It2 __f2,
                                                 _Tp __v)
{
    for (; __f != __l; ++__f, ++__f2)
        __v = static_cast<_Tp &&>(__v) + *__f * *__f2;
    return __v;
}
template <class _It, class _It2, class _Tp, class _Fn, class _Fn2>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp inner_product(_It __f, _It __l, _It2 __f2,
                                                 _Tp __v, _Fn __sum,
                                                 _Fn2 __product)
{
    for (; __f != __l; ++__f, ++__f2)
        __v = __sum(static_cast<_Tp &&>(__v), __product(*__f, *__f2));
    return __v;
}
template <class _It, class _It2, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp transform_reduce(_It __f, _It __l, _It2 __f2,
                                                    _Tp __v)
{
    return __v1::inner_product(__f, __l, __f2, static_cast<_Tp &&>(__v));
}
template <class _It, class _It2, class _Tp, class _Fn, class _Fn2>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp transform_reduce(_It __f, _It __l, _It2 __f2,
                                                    _Tp __v, _Fn __sum,
                                                    _Fn2 __product)
{
    return __v1::inner_product(__f, __l, __f2, static_cast<_Tp &&>(__v), __sum,
                               __product);
}
template <class _It, class _Tp, class _Fn, class _Fn2>
[[nodiscard]] _VXX_CONSTEXPR20 _Tp transform_reduce(_It __f, _It __l, _Tp __v,
                                                    _Fn __sum, _Fn2 __one)
{
    for (; __f != __l; ++__f)
        __v = __sum(static_cast<_Tp &&>(__v), __one(*__f));
    return __v;
}
template <class _It, class _To, class _Fn>
_VXX_CONSTEXPR20 _To partial_sum(_It __f, _It __l, _To __to, _Fn __fn)
{
    if (__f == __l)
        return __to;
    __value_of<_It> __v(*__f);
    *__to = __v;
    while (++__f != __l) {
        __v = __fn(static_cast<__value_of<_It> &&>(__v), *__f);
        *++__to = __v;
    }
    return ++__to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To partial_sum(_It __f, _It __l, _To __to)
{
    if (__f == __l)
        return __to;
    __value_of<_It> __v(*__f);
    *__to = __v;
    while (++__f != __l) {
        __v = static_cast<__value_of<_It> &&>(__v) + *__f;
        *++__to = __v;
    }
    return ++__to;
}
template <class _It, class _To, class _Tp, class _Fn, class _Fn2>
_VXX_CONSTEXPR20 _To transform_exclusive_scan(_It __f, _It __l, _To __to,
                                              _Tp __v, _Fn __sum, _Fn2 __one)
{
    for (; __f != __l; ++__f, ++__to) {
        _Tp __next = __sum(__v, __one(*__f));
        *__to = static_cast<_Tp &&>(__v);
        __v = static_cast<_Tp &&>(__next);
    }
    return __to;
}
template <class _It, class _To, class _Tp, class _Fn>
_VXX_CONSTEXPR20 _To exclusive_scan(_It __f, _It __l, _To __to, _Tp __v,
                                    _Fn __fn)
{
    for (; __f != __l; ++__f, ++__to) {
        _Tp __next = __fn(__v, *__f);
        *__to = static_cast<_Tp &&>(__v);
        __v = static_cast<_Tp &&>(__next);
    }
    return __to;
}
template <class _It, class _To, class _Tp>
_VXX_CONSTEXPR20 _To exclusive_scan(_It __f, _It __l, _To __to, _Tp __v)
{
    for (; __f != __l; ++__f, ++__to) {
        _Tp __next = __v + *__f;
        *__to = static_cast<_Tp &&>(__v);
        __v = static_cast<_Tp &&>(__next);
    }
    return __to;
}
template <class _It, class _To, class _Fn, class _Tp>
_VXX_CONSTEXPR20 _To inclusive_scan(_It __f, _It __l, _To __to, _Fn __fn,
                                    _Tp __v)
{
    for (; __f != __l; ++__f, ++__to) {
        __v = __fn(static_cast<_Tp &&>(__v), *__f);
        *__to = __v;
    }
    return __to;
}
template <class _It, class _To, class _Fn>
_VXX_CONSTEXPR20 _To inclusive_scan(_It __f, _It __l, _To __to, _Fn __fn)
{
    return __v1::partial_sum(__f, __l, __to, __fn);
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To inclusive_scan(_It __f, _It __l, _To __to)
{
    return __v1::partial_sum(__f, __l, __to);
}
template <class _It, class _To, class _Fn, class _Fn2, class _Tp>
_VXX_CONSTEXPR20 _To transform_inclusive_scan(_It __f, _It __l, _To __to,
                                              _Fn __sum, _Fn2 __one, _Tp __v)
{
    for (; __f != __l; ++__f, ++__to) {
        __v = __sum(static_cast<_Tp &&>(__v), __one(*__f));
        *__to = __v;
    }
    return __to;
}
template <class _It, class _To, class _Fn, class _Fn2>
_VXX_CONSTEXPR20 _To transform_inclusive_scan(_It __f, _It __l, _To __to,
                                              _Fn __sum, _Fn2 __one)
{
    if (__f == __l)
        return __to;
    __value_of<_It> __v = __one(*__f);
    *__to = __v;
    return __v1::transform_inclusive_scan(++__f, __l, ++__to, __sum, __one,
                                          __v);
}
template <class _It, class _To, class _Fn>
_VXX_CONSTEXPR20 _To adjacent_difference(_It __f, _It __l, _To __to, _Fn __fn)
{
    if (__f == __l)
        return __to;
    __value_of<_It> __before(*__f);
    *__to = __before;
    while (++__f != __l) {
        __value_of<_It> __v(*__f);
        *++__to = __fn(__v, static_cast<__value_of<_It> &&>(__before));
        __before = static_cast<__value_of<_It> &&>(__v);
    }
    return ++__to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To adjacent_difference(_It __f, _It __l, _To __to)
{
    if (__f == __l)
        return __to;
    __value_of<_It> __before(*__f);
    *__to = __before;
    while (++__f != __l) {
        __value_of<_It> __v(*__f);
        *++__to = __v - static_cast<__value_of<_It> &&>(__before);
        __before = static_cast<__value_of<_It> &&>(__v);
    }
    return ++__to;
}
template <class _It, class _Tp>
_VXX_CONSTEXPR20 void iota(_It __f, _It __l, _Tp __v)
{
    for (; __f != __l; ++__f, ++__v)
        *__f = __v;
}

// [numeric.ops.gcd], [numeric.ops.lcm].  By Stein's method: shifts and subtractions
template <class _Tp, class _Up>
[[nodiscard]] constexpr common_type_t<_Tp, _Up> gcd(_Tp __t, _Up __u)
{
    static_assert(__is_integral(_Tp) && __is_integral(_Up) &&
                      !__is_same(__remove_cv(_Tp), bool) &&
                      !__is_same(__remove_cv(_Up), bool),
                  "gcd is of integers [numeric.ops.gcd]/1");
    using _Rp = common_type_t<_Tp, _Up>;
    using _Word = __make_unsigned(_Rp);
    _Word __a = __t < 0 ? _Word(0) - static_cast<_Word>(__t)
                        : static_cast<_Word>(__t),
          __b = __u < 0 ? _Word(0) - static_cast<_Word>(__u)
                        : static_cast<_Word>(__u);
    if (!__a || !__b)
        return static_cast<_Rp>(__a | __b);
    if constexpr (sizeof(_Word) <= 8) {
        const int __twos = __builtin_ctzll(__a | __b);
        __a = static_cast<_Word>(__a >> __builtin_ctzll(__a));
        while (__b) {
            __b = static_cast<_Word>(__b >> __builtin_ctzll(__b));
            if (__a > __b) {
                const _Word __c = __a;
                __a = __b;
                __b = __c;
            }
            __b = static_cast<_Word>(__b - __a);
        }
        return static_cast<_Rp>(__a << __twos);
    } else {
        while (__b) {
            const _Word __c = __a % __b;
            __a = __b;
            __b = __c;
        }
        return static_cast<_Rp>(__a);
    }
}
template <class _Tp, class _Up>
[[nodiscard]] constexpr common_type_t<_Tp, _Up> lcm(_Tp __t, _Up __u)
{
    using _Rp = common_type_t<_Tp, _Up>;
    if (!__t || !__u)
        return 0;
    const _Rp __a = __t < 0 ? _Rp(-static_cast<_Rp>(__t)) : _Rp(__t),
              __b = __u < 0 ? _Rp(-static_cast<_Rp>(__u)) : _Rp(__u);
    return __a / __v1::gcd(__a, __b) * __b;
}

#if __cplusplus >= 202002L
// [numeric.ops.midpoint]
template <class _Tp>
    requires(__is_arithmetic(_Tp) && !__is_same(_Tp, bool))
constexpr _Tp midpoint(_Tp __a, _Tp __b) noexcept
{
    if constexpr (__is_integral(_Tp)) {
        using _Word = __make_unsigned(_Tp);
        return __a <= __b ? _Tp(__a + _Tp(_Word(_Word(__b) - _Word(__a)) / 2))
                          : _Tp(__a - _Tp(_Word(_Word(__a) - _Word(__b)) / 2));
    } else {
        constexpr _Tp __high = __is_same(_Tp, float)    ? _Tp(__FLT_MAX__ / 2)
                               : __is_same(_Tp, double) ? _Tp(__DBL_MAX__ / 2)
                                                        : _Tp(__LDBL_MAX__ / 2);
        constexpr _Tp __low = __is_same(_Tp, float)    ? _Tp(__FLT_MIN__ * 2)
                              : __is_same(_Tp, double) ? _Tp(__DBL_MIN__ * 2)
                                                       : _Tp(__LDBL_MIN__ * 2);
        const _Tp __x = __a < 0 ? -__a : __a, __y = __b < 0 ? -__b : __b;
        if (__x <= __high && __y <= __high)
            return (__a + __b) / 2;
        if (__x < __low)
            return __a + __b / 2;
        if (__y < __low)
            return __a / 2 + __b;
        return __a / 2 + __b / 2;
    }
}
template <class _Tp>
    requires(__is_object(_Tp))
constexpr _Tp *midpoint(_Tp *__a, _Tp *__b)
{
    return __a + (__b - __a) / 2;
}
#endif

} // namespace __v1
} // namespace std
