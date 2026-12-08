/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

I4 vadd(I4 a, I4 b)
{
    return a + b;
}

I2 vpair(int x, I2 a, double d, I2 b)
{
    I2 r = {a[0] + x + b[0], a[1] + static_cast<int>(d) + b[1]};
    return r;
}

int vmany(I4 a, I4 b, I4 c, I4 d, I4 e, I4 f, I4 g, I4 h, int x, I4 i, I2 j)
{
    return a[0] + b[1] + c[2] + d[3] + e[0] * 3 + f[1] * 5 + g[2] * 7 +
           h[3] * 11 + x * 13 + i[1] * 17 + j[1] * 19;
}

One one(One a, int x)
{
    a.v[1] += x;
    return a;
}

Two two(Two a, Two b)
{
    Two r = {a.a + b.a, a.b * b.b};
    return r;
}

Four four(int x, Four a, Four b, Four c)
{
    Four r = {a.a + b.a, b.b + c.b, c.c + a.c, c.d};
    r.d[0] += x;
    return r;
}

Short shorts(Short a, Short b)
{
    Short r = {b.b, a.a};
    return r;
}

Five five(Five a)
{
    Five r = {a.e, a.d, a.c, a.b, a.a};
    return r;
}
