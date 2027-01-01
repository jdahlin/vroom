// Sequences of bits: what bitset and vector<bool> share.
#pragma once
#include <__v/memory.h>
#include <__v/string_view.h>

namespace std
{
inline namespace __v1
{

using __word = unsigned long;
inline constexpr size_t __word_bits = 64;

class __bit_reference
{
    __word *__p;
    __word __mask;

  public:
    constexpr __bit_reference(__word *__w, size_t __i) noexcept
        : __p(__w + __i / __word_bits), __mask(__word(1) << __i % __word_bits)
    {
    }
    constexpr __bit_reference(const __bit_reference &) noexcept = default;
    constexpr operator bool() const noexcept
    {
        return *__p & __mask;
    }
    constexpr bool operator~() const noexcept
    {
        return !(*__p & __mask);
    }
    // (const as well: what a proxy refers to is not the proxy)
    constexpr const __bit_reference &operator=(bool __b) const noexcept
    {
        if (__b)
            *__p |= __mask;
        else
            *__p &= ~__mask;
        return *this;
    }
    constexpr __bit_reference &operator=(const __bit_reference &__x) noexcept
    {
        static_cast<const __bit_reference &>(*this) = static_cast<bool>(__x);
        return *this;
    }
    constexpr __bit_reference &flip() noexcept
    {
        *__p ^= __mask;
        return *this;
    }
    friend constexpr void swap(__bit_reference __x,
                               __bit_reference __y) noexcept
    {
        const bool __b = __x;
        __x = static_cast<bool>(__y);
        __y = __b;
    }
    friend constexpr void swap(__bit_reference __x, bool &__y) noexcept
    {
        const bool __b = __x;
        __x = __y;
        __y = __b;
    }
    friend constexpr void swap(bool &__x, __bit_reference __y) noexcept
    {
        swap(__y, __x);
    }
};

template <bool __fixed> struct __bit_iterator {
    using iterator_category = random_access_iterator_tag;
    using value_type = bool;
    using difference_type = ptrdiff_t;
    using pointer = void;
    using reference = conditional_t<__fixed, bool, __bit_reference>;
    __word *__p;
    size_t __i;

    constexpr __bit_iterator() noexcept : __p(), __i()
    {
    }
    constexpr __bit_iterator(__word *__w, size_t __at) noexcept
        : __p(__w), __i(__at)
    {
    }
    constexpr __bit_iterator(
        conditional_t<__fixed, __bit_iterator<false>, __nothing> __x) noexcept
        : __p(__x.__p), __i(__x.__i)
    {
    }
    constexpr reference operator*() const noexcept
    {
        return __bit_reference(__p, __i);
    }
    constexpr reference operator[](ptrdiff_t __n) const noexcept
    {
        return __bit_reference(__p, __i + static_cast<size_t>(__n));
    }
    constexpr __bit_iterator &operator++() noexcept
    {
        ++__i;
        return *this;
    }
    constexpr __bit_iterator operator++(int) noexcept
    {
        return {__p, __i++};
    }
    constexpr __bit_iterator &operator--() noexcept
    {
        --__i;
        return *this;
    }
    constexpr __bit_iterator operator--(int) noexcept
    {
        return {__p, __i--};
    }
    constexpr __bit_iterator &operator+=(ptrdiff_t __n) noexcept
    {
        __i += static_cast<size_t>(__n);
        return *this;
    }
    constexpr __bit_iterator &operator-=(ptrdiff_t __n) noexcept
    {
        __i -= static_cast<size_t>(__n);
        return *this;
    }
    constexpr __bit_iterator operator+(ptrdiff_t __n) const noexcept
    {
        return {__p, __i + static_cast<size_t>(__n)};
    }
    constexpr __bit_iterator operator-(ptrdiff_t __n) const noexcept
    {
        return {__p, __i - static_cast<size_t>(__n)};
    }
    friend constexpr __bit_iterator operator+(ptrdiff_t __n,
                                              __bit_iterator __x) noexcept
    {
        return __x + __n;
    }
    friend constexpr ptrdiff_t operator-(__bit_iterator __x,
                                         __bit_iterator __y) noexcept
    {
        return static_cast<ptrdiff_t>(__x.__i - __y.__i);
    }
#define _VXX_COMPARE(__op)                                                     \
    friend constexpr bool operator __op(__bit_iterator __x,                    \
                                        __bit_iterator __y) noexcept           \
    {                                                                          \
        return __x.__i __op __y.__i;                                           \
    }
    _VXX_COMPARE(==)
    _VXX_COMPARE(!=)
    _VXX_COMPARE(<)
    _VXX_COMPARE(>)
    _VXX_COMPARE(<=)
    _VXX_COMPARE(>=)
#undef _VXX_COMPARE
};

// the n words of bits that start at bit i of p go to q, whose other bits are kept
constexpr void __copy_bits(const __word *__p, size_t __i, size_t __n,
                           __word *__q, size_t __j) noexcept
{
    while (__n) {
        // as many as are left of a word of q
        const size_t __at = __j % __word_bits, __from = __i % __word_bits;
        size_t __some = __word_bits - __at;
        if (__some > __n)
            __some = __n;
        if (__some > __word_bits - __from)
            __some = __word_bits - __from;
        const __word __mask = (~__word(0) >> (__word_bits - __some)) << __at;
        __word &__to = __q[__j / __word_bits];
        __to = (__to & ~__mask) |
               (((__p[__i / __word_bits] >> __from) << __at) & __mask);
        __i += __some;
        __j += __some;
        __n -= __some;
    }
}

} // namespace __v1
} // namespace std
