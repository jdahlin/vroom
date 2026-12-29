/*
 * __float128 comparisons, libgcc's "Soft float library routines":
 *
 *   __eqtf2  zero if neither is a NaN and a == b, else nonzero
 *   __netf2  zero if neither is a NaN and a == b, else nonzero
 *   __lttf2  negative if neither is a NaN and a < b, else zero or positive
 *   __letf2  zero or negative if neither is a NaN and a <= b, else positive
 *   __gttf2  positive if neither is a NaN and a > b, else zero or negative
 *   __getf2  zero or positive if neither is a NaN and a >= b, else negative
 *   __unordtf2  nonzero if either is a NaN
 *
 * The ordered ones all return -1, 0 or 1 for less, equal, greater (+0 and
 * -0 are equal); unordered gives 1 for eq, ne, lt and le, -1 for gt and ge,
 * so that the caller's test against zero is false for every ordered
 * relation.  These are the exact values the usual runtime returns.
 *
 * The result is a whole register: GCC's code tests all 64 bits of it (its
 * libgcc_cmp_return mode), clang's the low 32, which a negative long long
 * serves too.
 */
#include "runtime-internal.h"

/* signals: a quiet NaN is an invalid operand too, as of <, <=, > and >= (IEEE 754, 5.11) */
static int compare(vccrt_quad a, vccrt_quad b, int unordered, int signals)
{
    vccrt_quad_bits x = {.value = a}, y = {.value = b};
    int negative_a = (int)(x.words.half.high >> 63),
        negative_b = (int)(y.words.half.high >> 63);
    vccrt_u128 sign = (vccrt_u128)1 << 127,
               infinity = (vccrt_u128)0x7fff << 112;
    vccrt_u128 abs_a = x.words.all & ~sign, abs_b = y.words.all & ~sign;
    int less;

    if (abs_a > infinity || abs_b > infinity) {
        if (signals || __vccrt_quad_is_signalling(a) ||
            __vccrt_quad_is_signalling(b))
            vccrt_raise(VCCRT_INVALID);
        return unordered;
    }
    if (!(abs_a | abs_b))
        return 0;
    if (negative_a != negative_b)
        return negative_a ? -1 : 1;
    if (abs_a == abs_b)
        return 0;
    less = abs_a < abs_b;
    if (negative_a)
        less = !less;
    return less ? -1 : 1;
}

vccrt_i64 __eqtf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, 1, 0);
}

vccrt_i64 __netf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, 1, 0);
}

vccrt_i64 __lttf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, 1, 1);
}

vccrt_i64 __letf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, 1, 1);
}

vccrt_i64 __gttf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, -1, 1);
}

vccrt_i64 __getf2(vccrt_quad a, vccrt_quad b)
{
    return compare(a, b, -1, 1);
}

vccrt_i64 __unordtf2(vccrt_quad a, vccrt_quad b)
{
    vccrt_quad_bits x = {.value = a}, y = {.value = b};
    if (__vccrt_quad_is_signalling(a) || __vccrt_quad_is_signalling(b))
        vccrt_raise(VCCRT_INVALID);
    vccrt_u128 sign = (vccrt_u128)1 << 127,
               infinity = (vccrt_u128)0x7fff << 112;
    return (x.words.all & ~sign) > infinity || (y.words.all & ~sign) > infinity;
}
