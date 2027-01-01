// <bitset> [bitset.syn], without the stream operators, which are in __v/stream.h.  The bits past the last one are zero.
#pragma once
#include <__v/bits.h>
#include <__v/string.h>

namespace std
{
inline namespace __v1
{

template <size_t __n> class bitset
{
    static constexpr size_t __count = __n ? (__n - 1) / __word_bits + 1 : 1;
    static constexpr __word __last = __n % __word_bits
                                         ? (__word(1) << __n % __word_bits) - 1
                                         : (__n ? ~__word(0) : 0);
    __word __w[__count];

    template <class _Ch>
    constexpr void __read(const _Ch *__s, size_t __len, _Ch __zero, _Ch __one)
    {
        // (all the characters are looked at, and the first n count) [bitset.cons]/4
        for (size_t __i = 0; __i != __len; ++__i)
            if (!(__s[__i] == __zero) && !(__s[__i] == __one))
                __v1::__throw_invalid_argument("bitset");
        if (__len > __n)
            __len = __n;
        for (size_t __i = 0; __i != __len; ++__i)
            if (__s[__len - 1 - __i] == __one)
                __w[__i / __word_bits] |= __word(1) << __i % __word_bits;
    }

  public:
    using reference = __bit_reference;

    constexpr bitset() noexcept : __w{}
    {
    }
    constexpr bitset(unsigned long long __v) noexcept : __w{}
    {
        __w[0] = __count == 1 ? __v & __last : __v;
    }
    template <class _Ch, class _Tr, class _Al>
    _VXX_CONSTEXPR20 explicit bitset(const basic_string<_Ch, _Tr, _Al> &__s,
                                     size_t __i = 0,
                                     size_t __len = static_cast<size_t>(-1),
                                     _Ch __zero = _Ch('0'),
                                     _Ch __one = _Ch('1'))
        : __w{}
    {
        if (__i > __s.size())
            __v1::__throw_out_of_range("bitset");
        __read(__s.data() + __i,
               __len < __s.size() - __i ? __len : __s.size() - __i, __zero,
               __one);
    }
    template <class _Ch>
    _VXX_CONSTEXPR20 explicit bitset(const _Ch *__s,
                                     size_t __len = static_cast<size_t>(-1),
                                     _Ch __zero = _Ch('0'),
                                     _Ch __one = _Ch('1'))
        : __w{}
    {
        __read(__s,
               __len == static_cast<size_t>(-1) ? char_traits<_Ch>::length(__s)
                                                : __len,
               __zero, __one);
    }

    constexpr bitset &operator&=(const bitset &__x) noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] &= __x.__w[__i];
        return *this;
    }
    constexpr bitset &operator|=(const bitset &__x) noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] |= __x.__w[__i];
        return *this;
    }
    constexpr bitset &operator^=(const bitset &__x) noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] ^= __x.__w[__i];
        return *this;
    }
    constexpr bitset &operator<<=(size_t __k) noexcept
    {
        if (__k >= __n)
            return reset();
        const size_t __whole = __k / __word_bits, __bits = __k % __word_bits;
        for (size_t __i = __count; __i--;) {
            __word __v = 0;
            if (__i >= __whole)
                __v = __w[__i - __whole] << __bits;
            if (__bits && __i > __whole)
                __v |= __w[__i - __whole - 1] >> (__word_bits - __bits);
            __w[__i] = __v;
        }
        __w[__count - 1] &= __last;
        return *this;
    }
    constexpr bitset &operator>>=(size_t __k) noexcept
    {
        if (__k >= __n)
            return reset();
        const size_t __whole = __k / __word_bits, __bits = __k % __word_bits;
        for (size_t __i = 0; __i != __count; ++__i) {
            __word __v = 0;
            if (__i + __whole < __count)
                __v = __w[__i + __whole] >> __bits;
            if (__bits && __i + __whole + 1 < __count)
                __v |= __w[__i + __whole + 1] << (__word_bits - __bits);
            __w[__i] = __v;
        }
        return *this;
    }
    constexpr bitset operator<<(size_t __k) const noexcept
    {
        return bitset(*this) <<= __k;
    }
    constexpr bitset operator>>(size_t __k) const noexcept
    {
        return bitset(*this) >>= __k;
    }
    constexpr bitset &set() noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] = ~__word(0);
        __w[__count - 1] = __last;
        return *this;
    }
    constexpr bitset &set(size_t __i, bool __b = true)
    {
        __check(__i);
        (*this)[__i] = __b;
        return *this;
    }
    constexpr bitset &reset() noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] = 0;
        return *this;
    }
    constexpr bitset &reset(size_t __i)
    {
        return set(__i, false);
    }
    constexpr bitset operator~() const noexcept
    {
        return bitset(*this).flip();
    }
    constexpr bitset &flip() noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            __w[__i] = ~__w[__i];
        __w[__count - 1] &= __last;
        return *this;
    }
    constexpr bitset &flip(size_t __i)
    {
        __check(__i);
        (*this)[__i].flip();
        return *this;
    }
    constexpr bool operator[](size_t __i) const
    {
        return __w[__i / __word_bits] >> __i % __word_bits & 1;
    }
    constexpr reference operator[](size_t __i)
    {
        return {__w, __i};
    }
    constexpr unsigned long to_ulong() const
    {
        return static_cast<unsigned long>(to_ullong());
    }
    constexpr unsigned long long to_ullong() const
    {
        for (size_t __i = 1; __i < __count; ++__i)
            if (__w[__i])
                __v1::__throw_overflow_error("bitset");
        return __w[0];
    }
    template <class _Ch = char, class _Tr = char_traits<_Ch>,
              class _Al = allocator<_Ch>>
    _VXX_CONSTEXPR20 basic_string<_Ch, _Tr, _Al>
    to_string(_Ch __zero = _Ch('0'), _Ch __one = _Ch('1')) const
    {
        basic_string<_Ch, _Tr, _Al> __s(__n, __zero);
        for (size_t __i = 0; __i != __n; ++__i)
            if ((*this)[__i])
                __s[__n - 1 - __i] = __one;
        return __s;
    }
    constexpr size_t count() const noexcept
    {
        size_t __c = 0;
        for (size_t __i = 0; __i != __count; ++__i)
            __c += static_cast<size_t>(__builtin_popcountl(__w[__i]));
        return __c;
    }
    constexpr size_t size() const noexcept
    {
        return __n;
    }
    constexpr bool operator==(const bitset &__x) const noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            if (__w[__i] != __x.__w[__i])
                return false;
        return true;
    }
#if __cplusplus < 202002L
    bool operator!=(const bitset &__x) const noexcept
    {
        return !(*this == __x);
    }
#endif
    constexpr bool test(size_t __i) const
    {
        __check(__i);
        return (*this)[__i];
    }
    constexpr bool all() const noexcept
    {
        return count() == __n;
    }
    constexpr bool any() const noexcept
    {
        return !none();
    }
    constexpr bool none() const noexcept
    {
        for (size_t __i = 0; __i != __count; ++__i)
            if (__w[__i])
                return false;
        return true;
    }
    size_t __hashed() const noexcept
    {
        return __v1::__hash_bytes(__w, sizeof __w);
    }

  private:
    static constexpr void __check(size_t __i)
    {
        if (__i >= __n)
            __v1::__throw_out_of_range("bitset");
    }
};
template <size_t __n>
constexpr bitset<__n> operator&(const bitset<__n> &__x,
                                const bitset<__n> &__y) noexcept
{
    return bitset<__n>(__x) &= __y;
}
template <size_t __n>
constexpr bitset<__n> operator|(const bitset<__n> &__x,
                                const bitset<__n> &__y) noexcept
{
    return bitset<__n>(__x) |= __y;
}
template <size_t __n>
constexpr bitset<__n> operator^(const bitset<__n> &__x,
                                const bitset<__n> &__y) noexcept
{
    return bitset<__n>(__x) ^= __y;
}
template <size_t __n> struct hash<bitset<__n>> {
    size_t operator()(const bitset<__n> &__x) const noexcept
    {
        return __x.__hashed();
    }
};

} // namespace __v1
} // namespace std
