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
