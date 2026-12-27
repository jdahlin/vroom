/*
 * What code may call by name on macOS that its C library has not: isnanf (an
 * inline function of <math.h>, which some gcc.dg tests declare themselves),
 * C23's roundeven, fmaximum, fminimum, fmaximum_num and fminimum_num
 * (F.10.6.8, F.10.9.4 and F.10.9.5; clang makes them instructions there) and
 * GNU's mempcpy.  A program or a library that defines one keeps its own: a
 * member of libvcc.a is taken only for what is undefined.
 */
#include "runtime-internal.h"

#ifdef __APPLE__
int isnanf(float value)
{
    return __vccrt_float_is_nan(value);
}

/* FUNCTION in float, double and long double, which is double here */
#define FLOATING(SUFFIX, TYPE, ROUND, MAXIMUM, MINIMUM)                        \
    /* to an integer, halfway cases to the even one */                         \
    TYPE roundeven##SUFFIX(TYPE x)                                             \
    {                                                                          \
        __asm__("frintn " ROUND : "=w"(x) : "w"(x));                           \
        return x;                                                              \
    }                                                                          \
    /* a NaN if either is one, and -0 less than +0 */                          \
    TYPE fmaximum##SUFFIX(TYPE x, TYPE y)                                      \
    {                                                                          \
        __asm__(MAXIMUM : "=w"(x) : "w"(x), "w"(y));                           \
        return x;                                                              \
    }                                                                          \
    TYPE fminimum##SUFFIX(TYPE x, TYPE y)                                      \
    {                                                                          \
        __asm__(MINIMUM : "=w"(x) : "w"(x), "w"(y));                           \
        return x;                                                              \
    }                                                                          \
    /* the number where one is a NaN */                                        \
    TYPE fmaximum_num##SUFFIX(TYPE x, TYPE y)                                  \
    {                                                                          \
        if (x != x && y == y)                                                  \
            return y;                                                          \
        if (y != y && x == x)                                                  \
            return x;                                                          \
        return fmaximum##SUFFIX(x, y);                                         \
    }                                                                          \
    TYPE fminimum_num##SUFFIX(TYPE x, TYPE y)                                  \
    {                                                                          \
        if (x != x && y == y)                                                  \
            return y;                                                          \
        if (y != y && x == x)                                                  \
            return x;                                                          \
        return fminimum##SUFFIX(x, y);                                         \
    }

FLOATING(f, float, "%s0, %s1", "fmax %s0, %s1, %s2", "fmin %s0, %s1, %s2")
FLOATING(, double, "%d0, %d1", "fmax %d0, %d1, %d2", "fmin %d0, %d1, %d2")
FLOATING(l, long double, "%d0, %d1", "fmax %d0, %d1, %d2", "fmin %d0, %d1, %d2")

void *memcpy(void *to, const void *from, __SIZE_TYPE__ n);
void *mempcpy(void *to, const void *from, __SIZE_TYPE__ n)
{
    return (char *)memcpy(to, from, n) + n;
}
#endif
