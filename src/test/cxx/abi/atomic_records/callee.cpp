#include "shared.h"
long take(int k, One a, Mixed b, Derived c, Elements d, _Atomic(int) e, int last)
{
    return k + a.a * 2 + b.a * 3 + b.t * 5 + c.a * 7 + c.k * 11 + d.b * 13 + d.s[1] * 17 + e * 19 + last * 23;
}
Mixed give(int k)
{
    return Mixed{k, k + 1};
}
long sum(int n, ...)
{
    __builtin_va_list ap;
    long s = 0;
    __builtin_va_start(ap, n);
    while (n--) {
        Mixed m = __builtin_va_arg(ap, Mixed);
        s += m.a * 100 + m.t * 10;
        s += __builtin_va_arg(ap, int);
    }
    __builtin_va_end(ap);
    return s;
}
