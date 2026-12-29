/* int128.h: __int128 for a Windows host compiler that has none (the POSIX host's where the compiler does). */
#ifdef __SIZEOF_INT128__
/* clang and vcc have the type: the POSIX host's implementation is the compiler's own */
#include "../../host-posix/host/int128.h"
#else
#ifndef VCC_HOST_INT128_H
#define VCC_HOST_INT128_H
/*
 * 128-bit integers, MSVC: no compiler type, so a class with the operators the
 * code uses, two's complement in two words.  common/int128.h is the
 * interface; include/host-posix/host/int128.h is the other implementation
 * (the compiler's __int128).  Semantics are __int128's: conversions
 * truncate or extend by the source's signedness, mixed signedness is
 * unsigned, shifts by >= 128 are the caller's error.
 */
#include <bit>
#include <intrin.h>
#include <limits>
#include <stdint.h>
#include <type_traits>

namespace common
{

template <bool Signed> struct Wide { /* Int128 and UInt128 below */
    uint64_t lo = 0;
    uint64_t hi = 0;

    constexpr Wide() = default;
    template <class T, class = std::enable_if_t<std::is_integral_v<T>>>
    constexpr Wide(T v)
        : lo(static_cast<uint64_t>(v)),
          hi(std::is_signed_v<T> && static_cast<int64_t>(v) < 0 ? ~uint64_t{0}
                                                                : 0)
    {
    }
    template <bool S2> constexpr Wide(Wide<S2> o) : lo(o.lo), hi(o.hi)
    {
    }
    /* a floating value truncates toward zero (the caller keeps it in range) */
    template <class T, class = std::enable_if_t<std::is_floating_point_v<T>>,
              class = void>
    constexpr explicit Wide(T v)
    {
        const bool negative_value = v < 0;
        long double m = negative_value ? -static_cast<long double>(v)
                                       : static_cast<long double>(v);
        constexpr long double two64 = 18446744073709551616.0L;
        const long double high = m / two64;
        hi = static_cast<uint64_t>(high);
        lo = static_cast<uint64_t>(m - static_cast<long double>(hi) * two64);
        if (negative_value) {
            Wide r = -*this;
            lo = r.lo;
            hi = r.hi;
        }
    }
    constexpr Wide(uint64_t high, uint64_t low) : lo(low), hi(high)
    {
    }
    template <class T, class = std::enable_if_t<std::is_integral_v<T>>>
    constexpr explicit operator T() const
    {
        return static_cast<T>(lo);
    }
    constexpr explicit operator bool() const
    {
        return (lo | hi) != 0;
    }
    explicit operator double() const
    {
        if (Signed && static_cast<int64_t>(hi) < 0)
            return -static_cast<double>(-*this);
        return static_cast<double>(hi) * 18446744073709551616.0 +
               static_cast<double>(lo);
    }
    explicit operator long double() const
    {
        return static_cast<double>(*this);
    }
    explicit operator float() const
    {
        return static_cast<float>(static_cast<double>(*this));
    }

    constexpr bool negative() const
    {
        return Signed && static_cast<int64_t>(hi) < 0;
    }
    constexpr Wide operator+() const
    {
        return *this;
    }
    constexpr Wide operator~() const
    {
        return {~hi, ~lo};
    }
    constexpr Wide operator-() const
    {
        Wide r = ~*this;
        if (++r.lo == 0)
            ++r.hi;
        return r;
    }
    constexpr bool operator!() const
    {
        return (lo | hi) == 0;
    }
    constexpr Wide &operator++()
    {
        if (++lo == 0)
            ++hi;
        return *this;
    }
    constexpr Wide &operator--()
    {
        if (lo-- == 0)
            --hi;
        return *this;
    }
    constexpr Wide operator++(int)
    {
        Wide r = *this;
        ++*this;
        return r;
    }
    constexpr Wide operator--(int)
    {
        Wide r = *this;
        --*this;
        return r;
    }

    constexpr Wide &operator+=(Wide b)
    {
        uint64_t l = lo + b.lo;
        hi += b.hi + (l < lo);
        lo = l;
        return *this;
    }
    constexpr Wide &operator-=(Wide b)
    {
        uint64_t borrow = lo < b.lo;
        lo -= b.lo;
        hi -= b.hi + borrow;
        return *this;
    }
    constexpr Wide &operator&=(Wide b)
    {
        lo &= b.lo;
        hi &= b.hi;
        return *this;
    }
    constexpr Wide &operator|=(Wide b)
    {
        lo |= b.lo;
        hi |= b.hi;
        return *this;
    }
    constexpr Wide &operator^=(Wide b)
    {
        lo ^= b.lo;
        hi ^= b.hi;
        return *this;
    }
    constexpr Wide &operator<<=(int n)
    {
        n &= 127;
        if (n >= 64) {
            hi = lo << (n - 64);
            lo = 0;
        } else if (n) {
            hi = hi << n | lo >> (64 - n);
            lo <<= n;
        }
        return *this;
    }
    constexpr Wide &operator>>=(int n)
    {
        n &= 127;
        uint64_t fill = negative() ? ~uint64_t{0} : 0;
        if (n >= 64) {
            lo = n == 64 ? hi
                         : (Signed ? static_cast<uint64_t>(
                                         static_cast<int64_t>(hi) >> (n - 64))
                                   : hi >> (n - 64));
            hi = fill;
        } else if (n) {
            lo = lo >> n | hi << (64 - n);
            hi = Signed ? static_cast<uint64_t>(static_cast<int64_t>(hi) >> n)
                        : hi >> n;
        }
        return *this;
    }
    constexpr Wide &operator*=(Wide b)
    {
        /* the low 128 bits of the product do not depend on signedness */
        uint64_t hi_part;
        uint64_t low = umul64(lo, b.lo, &hi_part);
        hi_part += lo * b.hi + hi * b.lo;
        lo = low;
        hi = hi_part;
        return *this;
    }
    Wide &operator/=(Wide b)
    {
        divide(b, nullptr);
        return *this;
    }
    Wide &operator%=(Wide b)
    {
        Wide r;
        divide(b, &r);
        *this = r;
        return *this;
    }

    /* *this becomes the quotient; *remainder, if asked, the remainder */
    void divide(Wide b, Wide *remainder)
    {
        bool neg_q = negative() != b.negative(), neg_r = negative();
        Wide<false> n = negative() ? Wide<false>(-*this) : Wide<false>(*this);
        Wide<false> d = b.negative() ? Wide<false>(-b) : Wide<false>(b);
        Wide<false> q, r;
        for (int i = 127; i >= 0; i--) {
            r <<= 1;
            r.lo |= (i >= 64 ? n.hi >> (i - 64) : n.lo >> i) & 1;
            if (!(r < d)) {
                r -= d;
                if (i >= 64)
                    q.hi |= uint64_t{1} << (i - 64);
                else
                    q.lo |= uint64_t{1} << i;
            }
        }
        Wide quotient(q), rest(r);
        *this = neg_q ? -quotient : quotient;
        if (remainder)
            *remainder = neg_r ? -rest : rest;
    }

  private:
    static constexpr uint64_t umul64(uint64_t a, uint64_t b, uint64_t *high)
    {
        uint64_t a0 = a & 0xffffffff, a1 = a >> 32, b0 = b & 0xffffffff,
                 b1 = b >> 32;
        uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
        uint64_t mid = (p00 >> 32) + (p01 & 0xffffffff) + (p10 & 0xffffffff);
        *high = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
        return (mid << 32) | (p00 & 0xffffffff);
    }
};

using Int128 = Wide<true>;
using UInt128 = Wide<false>;

namespace detail
{
template <bool A, bool B> using Joined = Wide<A && B>;
template <class T> inline constexpr bool IsWide = false;
template <bool S> inline constexpr bool IsWide<Wide<S>> = true;
} // namespace detail

#define VCC_INT128_BINARY(op, assign)                                          \
    template <bool A, bool B>                                                  \
    constexpr detail::Joined<A, B> operator op(Wide<A> a, Wide<B> b)           \
    {                                                                          \
        detail::Joined<A, B> r(a);                                             \
        r assign detail::Joined<A, B>(b);                                      \
        return r;                                                              \
    }                                                                          \
    template <bool S, class T,                                                 \
              class = std::enable_if_t<std::is_integral_v<T>>>                 \
    constexpr Wide<S> operator op(Wide<S> a, T b)                              \
    {                                                                          \
        return a op Wide<S>(b);                                                \
    }                                                                          \
    template <bool S, class T,                                                 \
              class = std::enable_if_t<std::is_integral_v<T>>>                 \
    constexpr Wide<S> operator op(T a, Wide<S> b)                              \
    {                                                                          \
        return Wide<S>(a) op b;                                                \
    }
VCC_INT128_BINARY(+, +=)
VCC_INT128_BINARY(-, -=)
VCC_INT128_BINARY(*, *=)
VCC_INT128_BINARY(&, &=)
VCC_INT128_BINARY(|, |=)
VCC_INT128_BINARY(^, ^=)
#undef VCC_INT128_BINARY

template <bool A, bool B> detail::Joined<A, B> operator/(Wide<A> a, Wide<B> b)
{
    detail::Joined<A, B> r(a);
    r /= detail::Joined<A, B>(b);
    return r;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
Wide<S> operator/(Wide<S> a, T b)
{
    return a / Wide<S>(b);
}
template <bool A, bool B> detail::Joined<A, B> operator%(Wide<A> a, Wide<B> b)
{
    detail::Joined<A, B> r(a);
    r %= detail::Joined<A, B>(b);
    return r;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
Wide<S> operator%(Wide<S> a, T b)
{
    return a % Wide<S>(b);
}
template <bool S> constexpr Wide<S> operator<<(Wide<S> a, int n)
{
    a <<= n;
    return a;
}
template <bool S> constexpr Wide<S> operator>>(Wide<S> a, int n)
{
    a >>= n;
    return a;
}

template <bool A, bool B> constexpr bool operator==(Wide<A> a, Wide<B> b)
{
    return a.lo == b.lo && a.hi == b.hi;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
inline constexpr bool operator==(Wide<S> a, T b)
{
    return a == Wide<S>(b);
}
template <bool A, bool B> constexpr bool operator<(Wide<A> a, Wide<B> b)
{
    if constexpr (A && B) {
        if (a.hi != b.hi)
            return static_cast<int64_t>(a.hi) < static_cast<int64_t>(b.hi);
    } else {
        if (a.hi != b.hi)
            return a.hi < b.hi;
    }
    return a.lo < b.lo;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
constexpr bool operator<(Wide<S> a, T b)
{
    return a < Wide<S>(b);
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
constexpr bool operator<(T a, Wide<S> b)
{
    return Wide<S>(a) < b;
}
template <bool A, class B> constexpr bool operator!=(Wide<A> a, B b)
{
    return !(a == b);
}
template <bool A, class B> constexpr bool operator>(Wide<A> a, B b)
{
    return b < a;
}
template <bool A, class B> constexpr bool operator<=(Wide<A> a, B b)
{
    return !(b < a);
}
template <bool A, class B> constexpr bool operator>=(Wide<A> a, B b)
{
    return !(a < b);
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
constexpr bool operator>(T a, Wide<S> b)
{
    return b < a;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
inline constexpr bool operator<=(T a, Wide<S> b)
{
    return !(b < a);
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
inline constexpr bool operator>=(T a, Wide<S> b)
{
    return !(a < b);
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
inline constexpr bool operator==(T a, Wide<S> b)
{
    return b == a;
}
template <bool S, class T, class = std::enable_if_t<std::is_integral_v<T>>>
inline constexpr bool operator!=(T a, Wide<S> b)
{
    return !(b == a);
}

inline int popcount128(UInt128 v)
{
    return std::popcount(v.lo) + std::popcount(v.hi);
}

} // namespace common

/* __int128's limits, which <limits> has for the compiler's own types */
template <bool S> struct std::numeric_limits<common::Wide<S>> {
    static constexpr bool is_specialized = true;
    static constexpr bool is_signed = S;
    static constexpr bool is_integer = true;
    static constexpr int digits = S ? 127 : 128;
    static constexpr common::Wide<S> min()
    {
        if (S)
            return common::Wide<S>(uint64_t{1} << 63, 0);
        return common::Wide<S>(0, 0);
    }
    static constexpr common::Wide<S> max()
    {
        if (S)
            return common::Wide<S>(~uint64_t{0} >> 1, ~uint64_t{0});
        return common::Wide<S>(~uint64_t{0}, ~uint64_t{0});
    }
    static constexpr common::Wide<S> lowest()
    {
        return min();
    }
};
#endif
#endif
