// [ext:clang_builtin_functions] __builtin_ldexp and __builtin_frexp of every
// width are calls of the C library's functions
/* cxx-run-vflags: -fvir-cxx=only */
/* (the test program's own libm: the runtime has none) */
#define LIBRARY(name, type)                                                     \
    extern "C" type ldexp##name(type x, int e)                                  \
    {                                                                          \
        for (; e > 0; e--)                                                     \
            x *= 2;                                                            \
        for (; e < 0; e++)                                                     \
            x /= 2;                                                            \
        return x;                                                              \
    }                                                                          \
    extern "C" type frexp##name(type x, int *e)                                 \
    {                                                                          \
        *e = 0;                                                                \
        while (x >= 1) {                                                       \
            x /= 2;                                                            \
            ++*e;                                                              \
        }                                                                      \
        return x;                                                              \
    }
LIBRARY(, double)
LIBRARY(f, float)
LIBRARY(l, long double)

__attribute__((noinline)) int check(volatile double x, volatile float f,
                                    volatile long double l, volatile int e)
{
    int exponent = 0;
    if (__builtin_ldexp(x, e) != 12.0 || __builtin_ldexpf(f, e) != 12.0f ||
        __builtin_ldexpl(l, e) != 12.0L)
        return 1;
    if (__builtin_frexp(12.0, &exponent) != 0.75 || exponent != 4)
        return 2;
    if (__builtin_frexpf(12.0f, &exponent) != 0.75f || exponent != 4)
        return 3;
    if (__builtin_frexpl(12.0L, &exponent) != 0.75L || exponent != 4)
        return 4;
    return 0;
}

int main()
{
    return check(3.0, 3.0f, 3.0L, 2);
}
