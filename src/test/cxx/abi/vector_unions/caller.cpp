/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

int main()
{
    Vectors v = {{1, 2, 3, 4}}, w = {{5, 6, 7, 8}};
    v = vectors(2, v, 3.0, w);
    printf("vectors %u %u %u %u\n", v.w[0], v.w[1], v.w[2], v.w[3]);
    Integers i, j;
    i.u[0] = 1ull << 40;
    i.u[1] = 2;
    j.u[0] = 3;
    j.u[1] = 1ull << 33;
    i = integers(2, i, 3.0, j);
    printf("integers %llu %llu\n", i.u[0], i.u[1]);
    Reals r, s;
    for (int k = 0; k < 4; k++) {
        r.f[k] = static_cast<float>(k) + 0.5f;
        s.f[k] = static_cast<float>(k) * 10;
    }
    r = reals(2, r, 3.0, s);
    printf("reals %g %g %g %g\n", static_cast<double>(r.f[0]),
           static_cast<double>(r.f[1]), static_cast<double>(r.f[2]),
           static_cast<double>(r.f[3]));
    Low l = {{0, 0, 5, 6}}, m = {{0, 0, 7, 8}};
    l.first = 1ll << 35;
    m.first = 9;
    l = low(2, l, 3.0, m);
    printf("low %lld %g %g\n", l.first, static_cast<double>(l.f[2]),
           static_cast<double>(l.f[3]));
    Halves h = {{1, 2}}, g = {{3, 4}};
    h = halves(2, h, 3.0, g);
    printf("halves %d %d\n", h.p[0], h.p[1]);
    Lone t = {{1, 2}}, u = {{3, 4}};
    t = lone(2, t, 3.0, u);
    printf("lone %d %d\n", t.p[0], t.p[1]);
    Beside b = beside(2, {{1, 2}, 3}, 3.0, {{4, 5}, 6});
    printf("beside %d %d %lld\n", b.p[0], b.p[1], b.n);
    Behind e = behind(2, {1.5, {1, 2, 3, 4}}, 3.0, {2.5, {5, 6, 7, 8}});
    printf("behind %g %d %d\n", e.d, e.s[0], e.s[3]);
    return 0;
}
