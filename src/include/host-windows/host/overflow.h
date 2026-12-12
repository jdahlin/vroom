#ifndef VCC_HOST_OVERFLOW_H
#define VCC_HOST_OVERFLOW_H
/* Overflow-checked arithmetic, MSVC: no builtins, so the operation in 128
   bits (every operand and result type is at most 64 bits wide) and a range
   check of the wrapped result.  common/checked-arithmetic.h is the interface. */
#include "common/int128.h"
#include <limits>

namespace common
{

namespace detail
{
template <class R> constexpr bool fits(Int128 v)
{
    return !(v < Int128(std::numeric_limits<R>::min())) &&
           !(Int128(std::numeric_limits<R>::max()) < v);
}
} // namespace detail

/* a 64-bit by 64-bit product is below 2^128 - 2^65, which wraps to a value
   outside every 64-bit type's range, so the range check still answers */
template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_add(A a, B b, R *r)
{
    Int128 v = Int128(a) + Int128(b);
    *r = static_cast<R>(v);
    return !detail::fits<R>(v);
}
template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_subtract(A a, B b, R *r)
{
    Int128 v = Int128(a) - Int128(b);
    *r = static_cast<R>(v);
    return !detail::fits<R>(v);
}
template <class A, class B, class R>
[[nodiscard]] constexpr bool overflow_multiply(A a, B b, R *r)
{
    Int128 v = Int128(a) * Int128(b);
    *r = static_cast<R>(v);
    return !detail::fits<R>(v);
}

/* 128-bit operands: the wrapped result checked by its signs (an unsigned one by
   its order), a product by dividing back; the 64-bit rule above would take
   every 128-bit result as in range. */
[[nodiscard]] inline bool overflow_add(Int128 a, Int128 b, Int128 *r)
{
    Int128 v = a + b;
    *r = v;
    return (a < Int128(0)) == (b < Int128(0)) &&
           (v < Int128(0)) != (a < Int128(0));
}
[[nodiscard]] inline bool overflow_subtract(Int128 a, Int128 b, Int128 *r)
{
    Int128 v = a - b;
    *r = v;
    return (a < Int128(0)) != (b < Int128(0)) &&
           (v < Int128(0)) != (a < Int128(0));
}
[[nodiscard]] inline bool overflow_multiply(Int128 a, Int128 b, Int128 *r)
{
    Int128 v = a * b;
    *r = v;
    if (a == Int128(0) || b == Int128(0))
        return false;
    if (a == Int128(-1))
        return b == std::numeric_limits<Int128>::min();
    if (b == Int128(-1))
        return a == std::numeric_limits<Int128>::min();
    return v / a != b;
}
[[nodiscard]] inline bool overflow_add(UInt128 a, UInt128 b, UInt128 *r)
{
    UInt128 v = a + b;
    *r = v;
    return v < a;
}
[[nodiscard]] inline bool overflow_subtract(UInt128 a, UInt128 b, UInt128 *r)
{
    *r = a - b;
    return a < b;
}
[[nodiscard]] inline bool overflow_multiply(UInt128 a, UInt128 b, UInt128 *r)
{
    UInt128 v = a * b;
    *r = v;
    return !(a == UInt128(0)) && v / a != b;
}

} // namespace common
#endif
