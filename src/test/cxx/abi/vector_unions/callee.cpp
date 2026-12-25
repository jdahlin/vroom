#include <stdarg.h>

#include "shared.h"

Vectors vectors(int a, Vectors x, double d, Vectors y)
{
    x.w += y.w * static_cast<unsigned>(a + static_cast<int>(d));
    return x;
}

Integers integers(int a, Integers x, double d, Integers y)
{
    x.u[0] += y.u[1] * static_cast<unsigned long long>(a);
    x.u[1] += y.u[0] * static_cast<unsigned long long>(d);
    return x;
}

Reals reals(int a, Reals x, double d, Reals y)
{
    for (int i = 0; i < 4; i++)
        x.f[i] = x.f[i] * static_cast<float>(a) +
                 y.f[3 - i] * static_cast<float>(d);
    return x;
}

Low low(int a, Low x, double d, Low y)
{
    x.first += y.first * a;
    x.f[2] = y.f[3] * static_cast<float>(d);
    return x;
}

Halves halves(int a, Halves x, double d, Halves y)
{
    x.p += y.p * (a + static_cast<int>(d));
    return x;
}

Lone lone(int a, Lone x, double d, Lone y)
{
    x.o += y.o * static_cast<long long>(a + static_cast<int>(d));
    return x;
}

Double one_double(int a, Double x, double d, Double y)
{
    x.d[0] += y.d[0] * a + d;
    return x;
}

DoubleOrWord double_or_word(int a, DoubleOrWord x, double d, DoubleOrWord y)
{
    x.n += y.n * a + static_cast<long long>(d);
    return x;
}

Beside beside(int a, Beside x, double d, Beside y)
{
    x.p += y.p * a;
    x.n -= y.n * static_cast<long long>(d);
    return x;
}

Behind behind(int a, Behind x, double d, Behind y)
{
    x.d += y.d * d;
    x.s[3] = static_cast<short>(y.s[0] + a);
    return x;
}

PairsOfTwo pairs_of_two(int a, PairsOfTwo x, double d, PairsOfTwo y)
{
    x.p[0] += y.p[1] * a;
    x.p[1] += y.p[0] * static_cast<int>(d);
    return x;
}

UnionAndPair union_and_pair(int a, UnionAndPair x, double d, UnionAndPair y)
{
    x.u.p += y.q * a;
    x.q += y.u.p * static_cast<int>(d);
    return x;
}

Big big(int a, Big x, double d, Big y)
{
    x.w[0] += y.w[1] * static_cast<unsigned>(a);
    x.w[1] += y.w[0] * static_cast<unsigned>(d);
    return x;
}

Packed packed(int a, Packed x, double d, Packed y)
{
    x.c = static_cast<char>(x.c + y.c);
    x.p += y.p * (a + static_cast<int>(d));
    return x;
}

Aligned aligned(int a, Aligned x, double d, Aligned y)
{
    x.p += y.p * (a + static_cast<int>(d));
    return x;
}

Wide wide(int a, Wide x, double d, Wide y)
{
    x.v[0] += y.v[7] * a;
    x.v[7] += y.v[0] * static_cast<int>(d);
    return x;
}

WideHalves wide_halves(int a, WideHalves x, double d, WideHalves y)
{
    _Float16 *to = reinterpret_cast<_Float16 *>(&x);
    to[0] = reinterpret_cast<const _Float16 *>(&y)[15];
    to[15] = static_cast<_Float16>(a + static_cast<int>(d));
    return x;
}

/* count times a Wide, a PairsOfTwo and an int */
int unnamed(int count, ...)
{
    va_list list;
    va_start(list, count);
    int sum = 0;
    for (int i = 0; i < count; i++) {
        const Wide w = va_arg(list, Wide);
        const PairsOfTwo p = va_arg(list, PairsOfTwo);
        sum = sum * 10 + w.v[0] + w.v[7] + p.p[0][1] + p.p[1][0] +
              va_arg(list, int);
    }
    va_end(list);
    return sum;
}
