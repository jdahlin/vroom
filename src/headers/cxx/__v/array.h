// <array> [array.syn].
#pragma once
#include <__v/iterator.h>

namespace std
{
inline namespace __v1
{

// (public, and its name not used: an aggregate [array.overview]/2)
template <class _Tp, size_t __n> struct array {
    using value_type = _Tp;
    using pointer = _Tp *;
    using const_pointer = const _Tp *;
    using reference = _Tp &;
    using const_reference = const _Tp &;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using iterator = _Tp *;
    using const_iterator = const _Tp *;
    using reverse_iterator = __v1::reverse_iterator<_Tp *>;
    using const_reverse_iterator = __v1::reverse_iterator<const _Tp *>;

    _Tp __e[__n];

    _VXX_CONSTEXPR20 void fill(const _Tp &__v)
    {
        for (size_t __i = 0; __i != __n; ++__i)
            __e[__i] = __v;
    }
    _VXX_CONSTEXPR20 void swap(array &__x) noexcept(is_nothrow_swappable_v<_Tp>)
    {
        using __v1::swap;
        for (size_t __i = 0; __i != __n; ++__i)
            swap(__e[__i], __x.__e[__i]);
    }
    constexpr _Tp *begin() noexcept
    {
        return __e;
    }
    constexpr const _Tp *begin() const noexcept
    {
        return __e;
    }
    constexpr _Tp *end() noexcept
    {
        return __e + __n;
    }
    constexpr const _Tp *end() const noexcept
    {
        return __e + __n;
    }
    constexpr const _Tp *cbegin() const noexcept
    {
        return __e;
    }
    constexpr const _Tp *cend() const noexcept
    {
        return __e + __n;
    }
    constexpr reverse_iterator rbegin() noexcept
    {
        return reverse_iterator(__e + __n);
    }
    constexpr const_reverse_iterator rbegin() const noexcept
    {
        return const_reverse_iterator(__e + __n);
    }
    constexpr reverse_iterator rend() noexcept
    {
        return reverse_iterator(__e);
    }
    constexpr const_reverse_iterator rend() const noexcept
    {
        return const_reverse_iterator(__e);
    }
    constexpr const_reverse_iterator crbegin() const noexcept
    {
        return const_reverse_iterator(__e + __n);
    }
    constexpr const_reverse_iterator crend() const noexcept
    {
        return const_reverse_iterator(__e);
    }
    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return false;
    }
    constexpr size_t size() const noexcept
    {
        return __n;
    }
    constexpr size_t max_size() const noexcept
    {
        return __n;
    }
    constexpr _Tp &operator[](size_t __i) noexcept
    {
        return __e[__i];
    }
    constexpr const _Tp &operator[](size_t __i) const noexcept
    {
        return __e[__i];
    }
    constexpr _Tp &at(size_t __i)
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("array::at");
        return __e[__i];
    }
    constexpr const _Tp &at(size_t __i) const
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("array::at");
        return __e[__i];
    }
    constexpr _Tp &front() noexcept
    {
        return __e[0];
    }
    constexpr const _Tp &front() const noexcept
    {
        return __e[0];
    }
    constexpr _Tp &back() noexcept
    {
        return __e[__n - 1];
    }
    constexpr const _Tp &back() const noexcept
    {
        return __e[__n - 1];
    }
    constexpr _Tp *data() noexcept
    {
        return __e;
    }
    constexpr const _Tp *data() const noexcept
    {
        return __e;
    }
};
// [array.zero]
template <class _Tp> struct array<_Tp, 0> {
    using value_type = _Tp;
    using pointer = _Tp *;
    using const_pointer = const _Tp *;
    using reference = _Tp &;
    using const_reference = const _Tp &;
    using size_type = size_t;
    using difference_type = ptrdiff_t;
    using iterator = _Tp *;
    using const_iterator = const _Tp *;
    using reverse_iterator = __v1::reverse_iterator<_Tp *>;
    using const_reverse_iterator = __v1::reverse_iterator<const _Tp *>;
    struct __empty {
    } __e;

    _VXX_CONSTEXPR20 void fill(const _Tp &)
    {
    }
    _VXX_CONSTEXPR20 void swap(array &) noexcept
    {
    }
#define _VXX_ZERO(_Result, __name, __const)                                    \
    constexpr _Result __name() __const noexcept                                \
    {                                                                          \
        return _Result(nullptr);                                               \
    }
    _VXX_ZERO(iterator, begin, )
    _VXX_ZERO(const_iterator, begin, const)
    _VXX_ZERO(iterator, end, )
    _VXX_ZERO(const_iterator, end, const)
    _VXX_ZERO(const_iterator, cbegin, const)
    _VXX_ZERO(const_iterator, cend, const)
    _VXX_ZERO(reverse_iterator, rbegin, )
    _VXX_ZERO(const_reverse_iterator, rbegin, const)
    _VXX_ZERO(reverse_iterator, rend, )
    _VXX_ZERO(const_reverse_iterator, rend, const)
    _VXX_ZERO(const_reverse_iterator, crbegin, const)
    _VXX_ZERO(const_reverse_iterator, crend, const)
    _VXX_ZERO(iterator, data, )
    _VXX_ZERO(const_iterator, data, const)
#undef _VXX_ZERO
    [[nodiscard]] constexpr bool empty() const noexcept
    {
        return true;
    }
    constexpr size_t size() const noexcept
    {
        return 0;
    }
    constexpr size_t max_size() const noexcept
    {
        return 0;
    }
    constexpr _Tp &operator[](size_t) const noexcept
    {
        __builtin_trap();
    }
    constexpr _Tp &front() const noexcept
    {
        __builtin_trap();
    }
    constexpr _Tp &back() const noexcept
    {
        __builtin_trap();
    }
    constexpr _Tp &at(size_t) const
    {
        __v1::__throw_out_of_range("array::at");
    }
};
template <class _Tp, class... _Up>
array(_Tp, _Up...) -> array<_Tp, 1 + sizeof...(_Up)>;

template <class _Tp, size_t __n>
_VXX_CONSTEXPR20 bool operator==(const array<_Tp, __n> &__x,
                                 const array<_Tp, __n> &__y)
{
    for (size_t __i = 0; __i != __n; ++__i)
        if (!(__x[__i] == __y[__i]))
            return false;
    return true;
}
#if __cplusplus >= 202002L
template <class _Tp, size_t __n>
constexpr __synth_result<_Tp> operator<=>(const array<_Tp, __n> &__x,
                                          const array<_Tp, __n> &__y)
{
    for (size_t __i = 0; __i != __n; ++__i)
        if (auto __c = __v1::__synth_three_way(__x[__i], __y[__i]); __c != 0)
            return __c;
    return strong_ordering::equal;
}
#else
template <class _Tp, size_t __n>
bool operator!=(const array<_Tp, __n> &__x, const array<_Tp, __n> &__y)
{
    return !(__x == __y);
}
template <class _Tp, size_t __n>
bool operator<(const array<_Tp, __n> &__x, const array<_Tp, __n> &__y)
{
    for (size_t __i = 0; __i != __n; ++__i) {
        if (__x[__i] < __y[__i])
            return true;
        if (__y[__i] < __x[__i])
            return false;
    }
    return false;
}
template <class _Tp, size_t __n>
bool operator>(const array<_Tp, __n> &__x, const array<_Tp, __n> &__y)
{
    return __y < __x;
}
template <class _Tp, size_t __n>
bool operator<=(const array<_Tp, __n> &__x, const array<_Tp, __n> &__y)
{
    return !(__y < __x);
}
template <class _Tp, size_t __n>
bool operator>=(const array<_Tp, __n> &__x, const array<_Tp, __n> &__y)
{
    return !(__x < __y);
}
#endif
template <class _Tp, size_t __n>
_VXX_CONSTEXPR20 enable_if_t<__n == 0 || is_swappable_v<_Tp>>
swap(array<_Tp, __n> &__x,
     array<_Tp, __n> &__y) noexcept(noexcept(__x.swap(__y)))
{
    __x.swap(__y);
}

// [array.tuple]
template <class _Tp, size_t __n>
struct tuple_size<array<_Tp, __n>> : integral_constant<size_t, __n> {};
template <size_t __i, class _Tp, size_t __n>
struct tuple_element<__i, array<_Tp, __n>> {
    static_assert(__i < __n, "no such element [array.tuple]/1");
    using type = _Tp;
};
template <size_t __i, class _Tp, size_t __n>
constexpr _Tp &get(array<_Tp, __n> &__a) noexcept
{
    static_assert(__i < __n, "no such element [array.tuple]/2");
    return __a.__e[__i];
}
template <size_t __i, class _Tp, size_t __n>
constexpr const _Tp &get(const array<_Tp, __n> &__a) noexcept
{
    static_assert(__i < __n, "no such element [array.tuple]/2");
    return __a.__e[__i];
}
template <size_t __i, class _Tp, size_t __n>
constexpr _Tp &&get(array<_Tp, __n> &&__a) noexcept
{
    static_assert(__i < __n, "no such element [array.tuple]/2");
    return static_cast<_Tp &&>(__a.__e[__i]);
}
template <size_t __i, class _Tp, size_t __n>
constexpr const _Tp &&get(const array<_Tp, __n> &&__a) noexcept
{
    static_assert(__i < __n, "no such element [array.tuple]/2");
    return static_cast<const _Tp &&>(__a.__e[__i]);
}

#if __cplusplus >= 202002L
// [array.creation]
template <class _Tp, size_t __n, size_t... __i>
constexpr array<__remove_cv(_Tp), __n>
__to_array(_Tp (&__a)[__n], integer_sequence<size_t, __i...>)
{
    return {{__a[__i]...}};
}
template <class _Tp, size_t __n>
constexpr array<__remove_cv(_Tp), __n> to_array(_Tp (&__a)[__n])
{
    return __v1::__to_array(__a, make_index_sequence<__n>());
}
template <class _Tp, size_t __n, size_t... __i>
constexpr array<__remove_cv(_Tp), __n>
__to_array(_Tp (&&__a)[__n], integer_sequence<size_t, __i...>)
{
    return {{static_cast<_Tp &&>(__a[__i])...}};
}
template <class _Tp, size_t __n>
constexpr array<__remove_cv(_Tp), __n> to_array(_Tp (&&__a)[__n])
{
    return __v1::__to_array(static_cast<_Tp(&&)[__n]>(__a),
                            make_index_sequence<__n>());
}
#endif

} // namespace __v1
} // namespace std
