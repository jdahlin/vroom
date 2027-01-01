// <algorithm> [algorithm.syn], the forms for iterators.
//
// Not here yet: the algorithms of std::ranges, and the overloads with an execution policy.
#pragma once
#include <__v/memory.h>

namespace std
{
inline namespace __v1
{

// [alg.nonmodifying]
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 bool all_of(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (!__p(*__f))
            return false;
    return true;
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 bool any_of(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f))
            return true;
    return false;
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 bool none_of(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f))
            return false;
    return true;
}
template <class _It, class _Fn>
_VXX_CONSTEXPR20 _Fn for_each(_It __f, _It __l, _Fn __fn)
{
    for (; __f != __l; ++__f)
        __fn(*__f);
    return __fn;
}
template <class _It, class _Size, class _Fn>
_VXX_CONSTEXPR20 _It for_each_n(_It __f, _Size __n, _Fn __fn)
{
    for (; __n > 0; --__n, ++__f)
        __fn(*__f);
    return __f;
}
template <class _It, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 _It find(_It __f, _It __l, const _Tp &__v)
{
    for (; __f != __l; ++__f)
        if (*__f == __v)
            break;
    return __f;
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 _It find_if(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f))
            break;
    return __f;
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 _It find_if_not(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (!__p(*__f))
            break;
    return __f;
}
template <class _It, class _Tp>
[[nodiscard]] _VXX_CONSTEXPR20 __difference_of<_It> count(_It __f, _It __l,
                                                          const _Tp &__v)
{
    __difference_of<_It> __n = 0;
    for (; __f != __l; ++__f)
        if (*__f == __v)
            ++__n;
    return __n;
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 __difference_of<_It> count_if(_It __f, _It __l,
                                                             _Pred __p)
{
    __difference_of<_It> __n = 0;
    for (; __f != __l; ++__f)
        if (__p(*__f))
            ++__n;
    return __n;
}

// those that compare for equality, with == or a program's predicate
struct __equal_objects {
    template <class _Tp, class _Up>
    constexpr bool operator()(const _Tp &__x, const _Up &__y) const
    {
        return static_cast<bool>(__x == __y);
    }
};
#define _VXX_EQUALITY(_VXX_PRED, _VXX_EQUAL, _VXX_PASS, _VXX_EQ)               \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 _It find_first_of(                          \
        _It __f, _It __l, _It2 __f2, _It2 __l2 _VXX_EQUAL)                     \
    {                                                                          \
        for (; __f != __l; ++__f)                                              \
            for (_It2 __i = __f2; __i != __l2; ++__i)                          \
                if (_VXX_EQ(*__f, *__i))                                       \
                    return __f;                                                \
        return __l;                                                            \
    }                                                                          \
    template <class _It _VXX_PRED>                                             \
    [[nodiscard]] _VXX_CONSTEXPR20 _It adjacent_find(_It __f,                  \
                                                     _It __l _VXX_EQUAL)       \
    {                                                                          \
        if (__f == __l)                                                        \
            return __l;                                                        \
        for (_It __i = __f; ++__i != __l; __f = __i)                           \
            if (_VXX_EQ(*__f, *__i))                                           \
                return __f;                                                    \
        return __l;                                                            \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 pair<_It, _It2> mismatch(                   \
        _It __f, _It __l, _It2 __f2, _It2 __l2 _VXX_EQUAL)                     \
    {                                                                          \
        for (; __f != __l && __f2 != __l2 && _VXX_EQ(*__f, *__f2);             \
             ++__f, ++__f2)                                                    \
            ;                                                                  \
        return {__f, __f2};                                                    \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 pair<_It, _It2> mismatch(                   \
        _It __f, _It __l, _It2 __f2 _VXX_EQUAL)                                \
    {                                                                          \
        for (; __f != __l && _VXX_EQ(*__f, *__f2); ++__f, ++__f2)              \
            ;                                                                  \
        return {__f, __f2};                                                    \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 bool equal(_It __f, _It __l,                \
                                              _It2 __f2 _VXX_EQUAL)            \
    {                                                                          \
        for (; __f != __l; ++__f, ++__f2)                                      \
            if (!(_VXX_EQ(*__f, *__f2)))                                       \
                return false;                                                  \
        return true;                                                           \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 bool equal(_It __f, _It __l, _It2 __f2,     \
                                              _It2 __l2 _VXX_EQUAL)            \
    {                                                                          \
        if constexpr (__is_random_access<_It> && __is_random_access<_It2>)     \
            if (__l - __f != __l2 - __f2)                                      \
                return false;                                                  \
        for (; __f != __l && __f2 != __l2; ++__f, ++__f2)                      \
            if (!(_VXX_EQ(*__f, *__f2)))                                       \
                return false;                                                  \
        return __f == __l && __f2 == __l2;                                     \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 _It search(_It __f, _It __l, _It2 __f2,     \
                                              _It2 __l2 _VXX_EQUAL)            \
    {                                                                          \
        for (;; ++__f) {                                                       \
            _It __i = __f;                                                     \
            for (_It2 __j = __f2;; ++__i, ++__j) {                             \
                if (__j == __l2)                                               \
                    return __f;                                                \
                if (__i == __l)                                                \
                    return __l;                                                \
                if (!(_VXX_EQ(*__i, *__j)))                                    \
                    break;                                                     \
            }                                                                  \
        }                                                                      \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 _It find_end(_It __f, _It __l, _It2 __f2,   \
                                                _It2 __l2 _VXX_EQUAL)          \
    {                                                                          \
        _It __found = __l;                                                     \
        if (__f2 == __l2)                                                      \
            return __found;                                                    \
        for (;; ++__f) {                                                       \
            __f = __v1::search(__f, __l, __f2, __l2 _VXX_PASS);                \
            if (__f == __l)                                                    \
                return __found;                                                \
            __found = __f;                                                     \
        }                                                                      \
    }                                                                          \
    template <class _It, class _Size, class _Tp _VXX_PRED>                     \
    [[nodiscard]] _VXX_CONSTEXPR20 _It search_n(_It __f, _It __l, _Size __n,   \
                                                const _Tp &__v _VXX_EQUAL)     \
    {                                                                          \
        if (__n <= 0)                                                          \
            return __f;                                                        \
        for (; __f != __l; ++__f) {                                            \
            if (!(_VXX_EQ(*__f, __v)))                                         \
                continue;                                                      \
            const _It __start = __f;                                           \
            _Size __k = __n;                                                   \
            for (;;) {                                                         \
                if (--__k <= 0)                                                \
                    return __start;                                            \
                if (++__f == __l)                                              \
                    return __l;                                                \
                if (!(_VXX_EQ(*__f, __v)))                                     \
                    break;                                                     \
            }                                                                  \
        }                                                                      \
        return __l;                                                            \
    }                                                                          \
    template <class _It _VXX_PRED>                                             \
    _VXX_CONSTEXPR20 _It unique(_It __f, _It __l _VXX_EQUAL)                   \
    {                                                                          \
        __f = __v1::adjacent_find(__f, __l _VXX_PASS);                         \
        if (__f == __l)                                                        \
            return __l;                                                        \
        _It __i = __f;                                                         \
        for (++__i; ++__i != __l;)                                             \
            if (!(_VXX_EQ(*__f, *__i)))                                        \
                *++__f = __v1::move(*__i);                                     \
        return ++__f;                                                          \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 bool is_permutation(                        \
        _It __f, _It __l, _It2 __f2, _It2 __l2 _VXX_EQUAL)                     \
    {                                                                          \
        for (; __f != __l && __f2 != __l2 && _VXX_EQ(*__f, *__f2);             \
             ++__f, ++__f2)                                                    \
            ;                                                                  \
        if (__v1::distance(__f, __l) != __v1::distance(__f2, __l2))            \
            return false;                                                      \
        for (_It __i = __f; __i != __l; ++__i) {                               \
            _It __j = __f;                                                     \
            while (__j != __i && !(_VXX_EQ(*__j, *__i)))                       \
                ++__j;                                                         \
            if (__j != __i)                                                    \
                continue;                                                      \
            size_t __n = 0, __m = 0;                                           \
            for (_It2 __k = __f2; __k != __l2; ++__k)                          \
                __n += _VXX_EQ(*__i, *__k) ? 1 : 0;                            \
            for (_It __k = __i; __k != __l; ++__k)                             \
                __m += _VXX_EQ(*__i, *__k) ? 1 : 0;                            \
            if (__n != __m)                                                    \
                return false;                                                  \
        }                                                                      \
        return true;                                                           \
    }                                                                          \
    template <class _It, class _It2 _VXX_PRED>                                 \
    [[nodiscard]] _VXX_CONSTEXPR20 bool is_permutation(_It __f, _It __l,       \
                                                       _It2 __f2 _VXX_EQUAL)   \
    {                                                                          \
        return __v1::is_permutation(__f, __l, __f2,                            \
                                    __v1::next(__f2, __v1::distance(__f, __l)) \
                                        _VXX_PASS);                            \
    }
#define _VXX_NO_COMMA
#define _VXX_COMMA_PRED , class _Pred
#define _VXX_COMMA_ARG , _Pred __p
#define _VXX_COMMA_PASS , __p
#define _VXX_WITH_EQUAL(__a, __b) __a == __b
#define _VXX_WITH_PRED(__a, __b) __p(__a, __b)
_VXX_EQUALITY(, , , _VXX_WITH_EQUAL)
_VXX_EQUALITY(_VXX_COMMA_PRED, _VXX_COMMA_ARG, _VXX_COMMA_PASS, _VXX_WITH_PRED)
#undef _VXX_EQUALITY
#undef _VXX_NO_COMMA
#undef _VXX_COMMA_PRED
#undef _VXX_COMMA_ARG
#undef _VXX_COMMA_PASS
#undef _VXX_WITH_EQUAL
#undef _VXX_WITH_PRED
template <class _It, class _Searcher>
[[nodiscard]] _VXX_CONSTEXPR20 _It search(_It __f, _It __l,
                                          const _Searcher &__s)
{
    return __s(__f, __l).first;
}

// [alg.modifying.operations].  Whether a copy between these is one of bytes: addresses of the same type
template <class _It, class _To> inline constexpr bool __copies_bytes = false;
template <class _Tp, class _Up>
inline constexpr bool __copies_bytes<_Tp *, _Up *> =
    __is_same(__remove_const(_Tp), _Up) && __is_trivially_copyable(_Up) &&
    !__is_volatile(_Tp);
template <class _It, class _To>
_VXX_CONSTEXPR20 _To copy(_It __f, _It __l, _To __to)
{
    if constexpr (__copies_bytes<_It, _To>)
        if (!__builtin_is_constant_evaluated()) {
            if (__f != __l)
                __builtin_memmove(
                    static_cast<void *>(__to), static_cast<const void *>(__f),
                    static_cast<size_t>(__l - __f) * sizeof(*__f));
            return __to + (__l - __f);
        }
    for (; __f != __l; ++__f, ++__to)
        *__to = *__f;
    return __to;
}
template <class _It, class _Size, class _To>
_VXX_CONSTEXPR20 _To copy_n(_It __f, _Size __n, _To __to)
{
    if constexpr (__is_random_access<_It>) {
        return __n > 0 ? __v1::copy(__f, __f + __n, __to) : __to;
    } else {
        if (__n > 0) {
            *__to = *__f;
            for (++__to; --__n > 0; ++__to)
                *__to = *++__f;
        }
        return __to;
    }
}
template <class _It, class _To, class _Pred>
_VXX_CONSTEXPR20 _To copy_if(_It __f, _It __l, _To __to, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f)) {
            *__to = *__f;
            ++__to;
        }
    return __to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To copy_backward(_It __f, _It __l, _To __to)
{
    if constexpr (__copies_bytes<_It, _To>)
        if (!__builtin_is_constant_evaluated()) {
            __to -= __l - __f;
            if (__f != __l)
                __builtin_memmove(
                    static_cast<void *>(__to), static_cast<const void *>(__f),
                    static_cast<size_t>(__l - __f) * sizeof(*__f));
            return __to;
        }
    while (__f != __l)
        *--__to = *--__l;
    return __to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To move(_It __f, _It __l, _To __to)
{
    if constexpr (__copies_bytes<_It, _To>)
        return __v1::copy(__f, __l, __to);
    else
        for (; __f != __l; ++__f, ++__to)
            *__to = __v1::move(*__f);
    return __to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To move_backward(_It __f, _It __l, _To __to)
{
    if constexpr (__copies_bytes<_It, _To>)
        return __v1::copy_backward(__f, __l, __to);
    else
        while (__f != __l)
            *--__to = __v1::move(*--__l);
    return __to;
}
template <class _It, class _It2>
_VXX_CONSTEXPR20 void iter_swap(_It __a, _It2 __b)
{
    using __v1::swap;
    swap(*__a, *__b);
}
template <class _It, class _It2>
_VXX_CONSTEXPR20 _It2 swap_ranges(_It __f, _It __l, _It2 __f2)
{
    for (; __f != __l; ++__f, ++__f2)
        __v1::iter_swap(__f, __f2);
    return __f2;
}
template <class _It, class _To, class _Fn>
_VXX_CONSTEXPR20 _To transform(_It __f, _It __l, _To __to, _Fn __fn)
{
    for (; __f != __l; ++__f, ++__to)
        *__to = __fn(*__f);
    return __to;
}
template <class _It, class _It2, class _To, class _Fn>
_VXX_CONSTEXPR20 _To transform(_It __f, _It __l, _It2 __f2, _To __to, _Fn __fn)
{
    for (; __f != __l; ++__f, ++__f2, ++__to)
        *__to = __fn(*__f, *__f2);
    return __to;
}
template <class _It, class _Tp>
_VXX_CONSTEXPR20 void replace(_It __f, _It __l, const _Tp &__old,
                              const _Tp &__v)
{
    for (; __f != __l; ++__f)
        if (*__f == __old)
            *__f = __v;
}
template <class _It, class _Pred, class _Tp>
_VXX_CONSTEXPR20 void replace_if(_It __f, _It __l, _Pred __p, const _Tp &__v)
{
    for (; __f != __l; ++__f)
        if (__p(*__f))
            *__f = __v;
}
template <class _It, class _To, class _Tp>
_VXX_CONSTEXPR20 _To replace_copy(_It __f, _It __l, _To __to, const _Tp &__old,
                                  const _Tp &__v)
{
    for (; __f != __l; ++__f, ++__to)
        if (*__f == __old)
            *__to = __v;
        else
            *__to = *__f;
    return __to;
}
template <class _It, class _To, class _Pred, class _Tp>
_VXX_CONSTEXPR20 _To replace_copy_if(_It __f, _It __l, _To __to, _Pred __p,
                                     const _Tp &__v)
{
    for (; __f != __l; ++__f, ++__to)
        if (__p(*__f))
            *__to = __v;
        else
            *__to = *__f;
    return __to;
}
template <class _It, class _Tp>
_VXX_CONSTEXPR20 void fill(_It __f, _It __l, const _Tp &__v)
{
    if constexpr (__is_pointer(_It) && __is_scalar(_Tp)) {
        // (a copy: a store through an address could else change it)
        const _Tp __one = __v;
        for (; __f != __l; ++__f)
            *__f = __one;
    } else {
        for (; __f != __l; ++__f)
            *__f = __v;
    }
}
template <class _It, class _Size, class _Tp>
_VXX_CONSTEXPR20 _It fill_n(_It __f, _Size __n, const _Tp &__v)
{
    for (; __n > 0; --__n, ++__f)
        *__f = __v;
    return __f;
}
template <class _It, class _Fn>
_VXX_CONSTEXPR20 void generate(_It __f, _It __l, _Fn __fn)
{
    for (; __f != __l; ++__f)
        *__f = __fn();
}
template <class _It, class _Size, class _Fn>
_VXX_CONSTEXPR20 _It generate_n(_It __f, _Size __n, _Fn __fn)
{
    for (; __n > 0; --__n, ++__f)
        *__f = __fn();
    return __f;
}
template <class _It, class _Tp>
_VXX_CONSTEXPR20 _It remove(_It __f, _It __l, const _Tp &__v)
{
    __f = __v1::find(__f, __l, __v);
    if (__f == __l)
        return __l;
    for (_It __i = __f; ++__i != __l;)
        if (!(*__i == __v)) {
            *__f = __v1::move(*__i);
            ++__f;
        }
    return __f;
}
template <class _It, class _Pred>
_VXX_CONSTEXPR20 _It remove_if(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f))
            break;
    if (__f == __l)
        return __l;
    for (_It __i = __f; ++__i != __l;)
        if (!__p(*__i)) {
            *__f = __v1::move(*__i);
            ++__f;
        }
    return __f;
}
template <class _It, class _To, class _Tp>
_VXX_CONSTEXPR20 _To remove_copy(_It __f, _It __l, _To __to, const _Tp &__v)
{
    for (; __f != __l; ++__f)
        if (!(*__f == __v)) {
            *__to = *__f;
            ++__to;
        }
    return __to;
}
template <class _It, class _To, class _Pred>
_VXX_CONSTEXPR20 _To remove_copy_if(_It __f, _It __l, _To __to, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (!__p(*__f)) {
            *__to = *__f;
            ++__to;
        }
    return __to;
}
template <class _It, class _To, class _Pred>
_VXX_CONSTEXPR20 _To unique_copy(_It __f, _It __l, _To __to, _Pred __p)
{
    if (__f == __l)
        return __to;
    if constexpr (__is_forward<_It>) {
        _It __kept = __f;
        *__to = *__f;
        for (++__to; ++__f != __l;)
            if (!__p(*__kept, *__f)) {
                __kept = __f;
                *__to = *__f;
                ++__to;
            }
    } else {
        __value_of<_It> __kept(*__f);
        *__to = __kept;
        for (++__to; ++__f != __l;)
            if (!__p(__kept, *__f)) {
                __kept = *__f;
                *__to = __kept;
                ++__to;
            }
    }
    return __to;
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To unique_copy(_It __f, _It __l, _To __to)
{
    return __v1::unique_copy(__f, __l, __to, __equal_objects());
}
template <class _It> _VXX_CONSTEXPR20 void reverse(_It __f, _It __l)
{
    if constexpr (__is_random_access<_It>) {
        if (__f != __l)
            for (--__l; __f < __l; ++__f, --__l)
                __v1::iter_swap(__f, __l);
    } else {
        for (; __f != __l && __f != --__l; ++__f)
            __v1::iter_swap(__f, __l);
    }
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To reverse_copy(_It __f, _It __l, _To __to)
{
    for (; __f != __l; ++__to)
        *__to = *--__l;
    return __to;
}
template <class _It> _VXX_CONSTEXPR20 _It rotate(_It __f, _It __m, _It __l)
{
    if (__f == __m)
        return __l;
    if (__m == __l)
        return __f;
    if constexpr (__is_random_access<_It>) {
        // (each element moves at most twice, in order)
        const _It __r = __f + (__l - __m);
        __v1::reverse(__f, __m);
        __v1::reverse(__m, __l);
        __v1::reverse(__f, __l);
        return __r;
    } else {
        _It __next = __m;
        do {
            __v1::iter_swap(__f, __next);
            ++__f;
            if (__f == __m)
                __m = __next;
        } while (++__next != __l);
        const _It __r = __f;
        for (__next = __m; __next != __l;) {
            __v1::iter_swap(__f, __next);
            ++__f;
            if (__f == __m)
                __m = ++__next;
            else if (++__next == __l)
                __next = __m;
        }
        return __r;
    }
}
template <class _It, class _To>
_VXX_CONSTEXPR20 _To rotate_copy(_It __f, _It __m, _It __l, _To __to)
{
    return __v1::copy(__f, __m, __v1::copy(__m, __l, __to));
}
#if __cplusplus >= 202002L
// [alg.shift]
template <class _It>
constexpr _It shift_left(_It __f, _It __l, __difference_of<_It> __n)
{
    _It __from = __f;
    for (; __n > 0; --__n, ++__from)
        if (__from == __l)
            return __f;
    return __v1::move(__from, __l, __f);
}
template <class _It>
constexpr _It shift_right(_It __f, _It __l, __difference_of<_It> __n)
{
    const auto __size = __v1::distance(__f, __l);
    if (__n <= 0)
        return __f;
    if (__n >= __size)
        return __l;
    if constexpr (__is_convertible(__category_of<_It>,
                                   bidirectional_iterator_tag))
        return __v1::move_backward(__f, __v1::next(__f, __size - __n), __l);
    else {
        // (as a rotation, whose first n no one may look at)
        return __v1::rotate(__f, __v1::next(__f, __size - __n), __l);
    }
}
#endif

// [alg.partitions]
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 bool is_partitioned(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l && __p(*__f); ++__f)
        ;
    for (; __f != __l; ++__f)
        if (__p(*__f))
            return false;
    return true;
}
template <class _It, class _Pred>
_VXX_CONSTEXPR20 _It partition(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l && __p(*__f); ++__f)
        ;
    if (__f == __l)
        return __f;
    if constexpr (__is_convertible(__category_of<_It>,
                                   bidirectional_iterator_tag)) {
        for (;;) {
            do {
                if (__f == --__l)
                    return __f;
            } while (!__p(*__l));
            __v1::iter_swap(__f, __l);
            do {
                if (++__f == __l)
                    return __f;
            } while (__p(*__f));
        }
    } else {
        for (_It __i = __f; ++__i != __l;)
            if (__p(*__i)) {
                __v1::iter_swap(__f, __i);
                ++__f;
            }
        return __f;
    }
}
template <class _It, class _To, class _To2, class _Pred>
_VXX_CONSTEXPR20 pair<_To, _To2> partition_copy(_It __f, _It __l, _To __yes,
                                                _To2 __no, _Pred __p)
{
    for (; __f != __l; ++__f)
        if (__p(*__f)) {
            *__yes = *__f;
            ++__yes;
        } else {
            *__no = *__f;
            ++__no;
        }
    return {__yes, __no};
}
template <class _It, class _Pred>
[[nodiscard]] _VXX_CONSTEXPR20 _It partition_point(_It __f, _It __l, _Pred __p)
{
    for (auto __n = __v1::distance(__f, __l); __n > 0;) {
        const auto __half = __n / 2;
        _It __mid = __v1::next(__f, __half);
        if (__p(*__mid)) {
            __f = ++__mid;
            __n -= __half + 1;
        } else {
            __n = __half;
        }
    }
    return __f;
}

// room for n objects, for those that sort or divide and keep the order
template <class _Tp> struct __buffer {
    _Tp *__first;
    size_t __n, __made = 0;
    _VXX_CONSTEXPR20 explicit __buffer(size_t __n)
        : __first(allocator<_Tp>().allocate(__n)), __n(__n)
    {
    }
    __buffer(const __buffer &) = delete;
    _VXX_CONSTEXPR20 ~__buffer()
    {
        if constexpr (!__is_trivially_destructible(_Tp))
            while (__made)
                __first[--__made].~_Tp();
        allocator<_Tp>().deallocate(__first, __n);
    }
    // moves n objects here
    template <class _It>
    _VXX_CONSTEXPR20 _Tp *__take(_It __from, size_t __count)
    {
        for (; __made != __count; ++__made, ++__from)
            ::new (static_cast<void *>(__first + __made))
                _Tp(__v1::move(*__from));
        return __first;
    }
};
template <class _It, class _Pred>
_It stable_partition(_It __f, _It __l, _Pred __p)
{
    for (; __f != __l && __p(*__f); ++__f)
        ;
    if (__f == __l)
        return __f;
    using _Tp = __value_of<_It>;
    __buffer<_Tp> __no(static_cast<size_t>(__v1::distance(__f, __l)));
    for (_It __i = __f; __i != __l; ++__i)
        if (__i != __f && __p(*__i)) {
            *__f = __v1::move(*__i);
            ++__f;
        } else {
            ::new (static_cast<void *>(__no.__first + __no.__made))
                _Tp(__v1::move(*__i));
            ++__no.__made;
        }
    __v1::move(__no.__first, __no.__first + __no.__made, __f);
    return __f;
}

// numbers in an array, in the order of <: the library's own code, once for each type
#define _VXX_SORTED(__type) void __sort(__type *, __type *) noexcept;
#define _VXX_SORTED_TYPES(_VXX_SORTED)                                         \
    _VXX_SORTED(signed char)                                                   \
    _VXX_SORTED(unsigned char)                                                 \
    _VXX_SORTED(char)                                                          \
    _VXX_SORTED(short)                                                         \
    _VXX_SORTED(unsigned short)                                                \
    _VXX_SORTED(int)                                                           \
    _VXX_SORTED(unsigned)                                                      \
    _VXX_SORTED(long)                                                          \
    _VXX_SORTED(unsigned long)                                                 \
    _VXX_SORTED(long long)                                                     \
    _VXX_SORTED(unsigned long long)                                            \
    _VXX_SORTED(float)                                                         \
    _VXX_SORTED(double)
_VXX_SORTED_TYPES(_VXX_SORTED)
#undef _VXX_SORTED
template <class _It> inline constexpr bool __sorted_in_library = false;
#ifndef _VXX_LIBRARY_SORT
template <class _Tp>
inline constexpr bool __sorted_in_library<_Tp *> =
    __is_arithmetic(_Tp) && sizeof(_Tp) <= 8 && !__is_same(_Tp, bool) &&
    !__is_same(_Tp, wchar_t) && !__is_same(_Tp, char16_t) &&
    !__is_same(_Tp, char32_t) &&
#if __cplusplus >= 202002L
    !__is_same(_Tp, char8_t) &&
#endif
    !__is_const(_Tp) && !__is_volatile(_Tp);
#endif

#define _VXX_IS_LESS
#define _VXX_CMP
#define _VXX_LESS
#define _VXX_PASS
#define _VXX_LT(__a, __b) ((__a) < (__b))
#include <__v/ordered.h>
#undef _VXX_IS_LESS
#undef _VXX_CMP
#undef _VXX_LESS
#undef _VXX_PASS
#undef _VXX_LT
#define _VXX_CMP , class _Cmp
#define _VXX_LESS , _Cmp __lt
#define _VXX_PASS , __lt
#define _VXX_LT(__a, __b) __lt(__a, __b)
#include <__v/ordered.h>
#undef _VXX_CMP
#undef _VXX_LESS
#undef _VXX_PASS
#undef _VXX_LT

template <class _It, class _Rng> void shuffle(_It __f, _It __l, _Rng &&__g)
{
    // a number below n, each as likely: the high half of a product, where the low half is not too small (Lemire's method)
    using _Word = unsigned long long;
    constexpr _Word __range = static_cast<_Word>(__g.max() - __g.min());
    const auto __word = [&]() -> _Word {
        if constexpr (__range == ~_Word(0)) {
            return static_cast<_Word>(__g() - __g.min());
        } else {
            _Word __w = 0, __have = 0;
            while (__have != ~_Word(0)) {
                __w =
                    __w * (__range + 1) + static_cast<_Word>(__g() - __g.min());
                const _Word __next = __have * (__range + 1) + __range;
                if (__next < __have)
                    break;
                __have = __next;
                if (__have > (~_Word(0) >> 1))
                    break;
            }
            return __w * 0x9e3779b97f4a7c15u;
        }
    };
    for (auto __n = __l - __f; __n > 1; --__n) {
        const _Word __bound = static_cast<_Word>(__n);
        unsigned __int128 __product =
            static_cast<unsigned __int128>(__word()) * __bound;
        if (static_cast<_Word>(__product) < __bound)
            for (const _Word __least = -__bound % __bound;
                 static_cast<_Word>(__product) < __least;)
                __product = static_cast<unsigned __int128>(__word()) * __bound;
        __v1::iter_swap(__f + (__n - 1),
                        __f +
                            static_cast<__difference_of<_It>>(__product >> 64));
    }
}
template <class _It, class _To, class _Distance, class _Rng>
_To sample(_It __f, _It __l, _To __to, _Distance __n, _Rng &&__g)
{
    const auto __below = [&](_Distance __k) {
        return static_cast<_Distance>(
            static_cast<unsigned long long>(__g() - __g.min()) %
            static_cast<unsigned long long>(__k));
    };
    if constexpr (__is_forward<_It>) {
        _Distance __left = static_cast<_Distance>(__v1::distance(__f, __l));
        for (; __n > 0 && __f != __l; ++__f, --__left)
            if (__below(__left) < __n) {
                *__to = *__f;
                ++__to;
                --__n;
            }
        return __to;
    } else {
        _Distance __k = 0;
        for (; __f != __l && __k < __n; ++__f, ++__k)
            __to[__k] = *__f;
        const _Distance __size = __k;
        for (; __f != __l; ++__f) {
            const _Distance __r = __below(++__k);
            if (__r < __n)
                __to[__r] = *__f;
        }
        return __to + __size;
    }
}

} // namespace __v1
} // namespace std
