//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

static volatile long source = 1;
static volatile double real = 1.0;

/* more values live across the calls than there are callee-saved registers */
__attribute__((noinline)) static long many(Zone &z)
{
    long a = source, b = source + 1, c = source + 2, d = source + 3,
         e = source + 4, f = source + 5, g = source + 6, h = source + 7,
         i = source + 8, j = source + 9, k = source + 10, l = source + 11;
    double p = real, q = real + 1, r = real + 2, s = real + 3, t = real + 4,
           u = real + 5, v = real + 6, w = real + 7;
    Pool<long> pool;
    long total = 0;

    for (int n = 0; n < 3; n++) {
        total += z.member(a);
        total += z.defined_later(b);
        total += Zone::fixed();
        total += z.dynamic();
        total += pool.size();
        total += twice(4);
        total += space::work(c);
        total += standard_syntax(d);
        total += a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h +
                 9 * i + 10 * j + 11 * k + 12 * l;
        total += static_cast<long>(p + 2 * q + 3 * r + 4 * s + 5 * t + 6 * u +
                                   7 * v + 8 * w);
        a++, b++, e++, l++;
        p++, w++;
    }
    return total;
}

int main()
{
    Zone z;
    z.base = 10;
    printf("%ld\n", many(z));
    return 0;
}
