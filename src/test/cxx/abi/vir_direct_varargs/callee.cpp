/* abi-vflags: -fvir-cxx=only */
#include <stdio.h>

#include "shared.h"

void take_list(int n, va_list ap)
{
    for (int i = 0; i < n; i++) {
        Pair p = __builtin_va_arg(ap, Pair);
        Floats f = __builtin_va_arg(ap, Floats);
        Doubles d = __builtin_va_arg(ap, Doubles);
        Mixed m = __builtin_va_arg(ap, Mixed);
        __builtin_va_arg(ap, Empty);
        Big b = __builtin_va_arg(ap, Big);
        __int128 w = __builtin_va_arg(ap, __int128);
        long double q = __builtin_va_arg(ap, long double);
        int k = __builtin_va_arg(ap, int);
        double x = __builtin_va_arg(ap, double);
        printf("%ld %ld %g %g %g %g %g %g %d %ld %ld %lx %lx %g %d %g\n", p.a,
               p.b, f.x, f.y, f.z, d.v[0], d.v[3], m.d, m.i, b.v[0], b.v[4],
               (long)(w >> 64), (long)w, (double)q, k, x);
    }
}

void take(int n, ...)
{
    va_list ap;
    __builtin_va_start(ap, n);
    take_list(n, ap);
    __builtin_va_end(ap);
}
