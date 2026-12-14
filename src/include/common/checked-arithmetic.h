/*
 * Checked arithmetic: sizes and offsets that come out of an input file
 * (objects, archives) and the constant folds whose overflow
 * is a diagnostic.  A bounds check written as `off + n <= size` is wrong
 * when the addition wraps; these say what they mean.  The only callers of
 * the compiler's overflow builtins in vcc's own code.
 *
 *   common::checked_range(off, n, size)   [off, off + n) lies inside [0, size)
 *   common::checked_add(a, b, &r)         r = a + b; false when it does not fit
 *   common::checked_subtract(a, b, &r)    r = a - b; false when it does not fit
 *   common::checked_multiply(a, b, &r)    r = a * b; false when it does not fit
 *
 * r is written either way (wrapped when it does not fit), as the builtins.
 */
#ifndef VCC_COMMON_CHECKED_ARITHMETIC_H
#define VCC_COMMON_CHECKED_ARITHMETIC_H

#include <stdint.h>
#include <host/overflow.h> /* overflow_add, overflow_subtract, overflow_multiply: true on overflow, *r wrapped */

namespace common
{

template <class A, class B, class R>
[[nodiscard]] constexpr bool checked_add(A a, B b, R *r)
{
    return !overflow_add(a, b, r);
}

template <class A, class B, class R>
[[nodiscard]] constexpr bool checked_subtract(A a, B b, R *r)
{
    return !overflow_subtract(a, b, r);
}

template <class A, class B, class R>
[[nodiscard]] constexpr bool checked_multiply(A a, B b, R *r)
{
    return !overflow_multiply(a, b, r);
}

static inline bool checked_range(uint64_t off, uint64_t n, uint64_t size)
{
    uint64_t end = 0;

    return checked_add(off, n, &end) && end <= size;
}

} // namespace common
#endif
