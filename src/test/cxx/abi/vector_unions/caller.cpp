//% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc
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
    Double dx, dy;
    dx.d[0] = 1.5;
    dy.d[0] = 2.25;
    dx = one_double(2, dx, 3.0, dy);
    printf("one_double %g\n", dx.d[0]);
    DoubleOrWord wx, wy;
    wx.n = 1ll << 35;
    wy.n = 9;
    wx = double_or_word(2, wx, 3.0, wy);
    printf("double_or_word %lld\n", wx.n);
    Beside b = beside(2, {{1, 2}, 3}, 3.0, {{4, 5}, 6});
    printf("beside %d %d %lld\n", b.p[0], b.p[1], b.n);
    Behind e = behind(2, {1.5, {1, 2, 3, 4}}, 3.0, {2.5, {5, 6, 7, 8}});
    printf("behind %g %d %d\n", e.d, e.s[0], e.s[3]);
    PairsOfTwo o, q;
    UnionAndPair n, z;
    Big c, f;
    for (int k = 0; k < 2; k++) {
        o.p[k] = Pair{k, k + 1};
        q.p[k] = Pair{k + 2, k + 3};
        c.w[k] = Words{1, 2, 3, 4} + static_cast<unsigned>(k);
        f.w[k] = Words{5, 6, 7, 8} * static_cast<unsigned>(k + 1);
    }
    n.u.p = z.q = Pair{1, 2};
    n.q = z.u.p = Pair{3, 4};
    o = pairs_of_two(2, o, 3.0, q);
    printf("pairs_of_two %d %d %d %d\n", o.p[0][0], o.p[0][1], o.p[1][0],
           o.p[1][1]);
    n = union_and_pair(2, n, 3.0, z);
    printf("union_and_pair %d %d %d %d\n", n.u.p[0], n.u.p[1], n.q[0], n.q[1]);
    c = big(2, c, 3.0, f);
    printf("big %u %u %u %u\n", c.w[0][0], c.w[0][3], c.w[1][0], c.w[1][3]);
    Packed pa = packed(2, {1, {2, 3}}, 3.0, {4, {5, 6}});
    printf("packed %d %d %d\n", pa.c, pa.p[0], pa.p[1]);
    Aligned al = aligned(2, {{1, 2}}, 3.0, {{3, 4}});
    printf("aligned %d %d\n", al.p[0], al.p[1]);
    Wide wi = {{1, 2, 3, 4, 5, 6, 7, 8}};
    wi = wide(2, wi, 3.0, wi);
    printf("wide %d %d %d\n", wi.v[0], wi.v[1], wi.v[7]);
    WideHalves wh = {}, wg = {};
    reinterpret_cast<_Float16 *>(&wg)[15] = static_cast<_Float16>(1.5);
    wh = wide_halves(2, wh, 3.0, wg);
    const _Float16 *halves_of = reinterpret_cast<const _Float16 *>(&wh);
    printf("wide_halves %g %g\n", static_cast<double>(halves_of[0]),
           static_cast<double>(halves_of[15]));
    printf("unnamed %d\n", unnamed(2, wi, o, 7, wi, q, 9));
    return 0;
}
