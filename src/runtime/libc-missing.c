/*
 * Three C library functions the Microsoft C runtime (UCRT) does not export
 * and that programs for the MSVC target call by name: ffs (POSIX), fabsf and
 * fabsl (declared by <math.h> as inline functions in C++ only).  Written on
 * the bits; no C library.
 */
#include "runtime-internal.h"

int ffs(int value)
{
    unsigned bits = (unsigned)value;
    int position = 1;

    if (!bits)
        return 0;
    while (!(bits & 1)) {
        bits >>= 1;
        position++;
    }
    return position;
}

float fabsf(float value)
{
    union {
        float f;
        unsigned u;
    } x = {value};

    x.u &= 0x7fffffffu;
    return x.f;
}

/* long double is a double on the MSVC target; elsewhere the helper is not used */
double fabsl(double value)
{
    union {
        double f;
        unsigned long long u;
    } x = {value};

    x.u &= 0x7fffffffffffffffull;
    return x.f;
}
