/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

long take_own(int k, Own x, int after)
{
    return k + x.a * 10 + x.b * 100 + after * 1000;
}

long take_member(int k, Member x, int after)
{
    return k + x.a * 10 + x.b * 100 + after * 1000;
}

long take_stack(long a, long b, long c, long d, long e, long f, long g,
                Own x, Member y, Big z, int after)
{
    return a + b + c + d + e + f + g + x.a * 10 + x.b * 100 + y.a * 1000 +
           y.b * 10000 + z.c * 100000 + after * 1000000;
}

Big make_big(long a)
{
    Big x = {a, a + 1, a + 2};
    return x;
}

Own make_own(long a)
{
    Own x = {a, a + 1};
    return x;
}

double take_doubles(int k, Doubles x)
{
    return k + x.a + x.b * 10 + x.c * 100 + x.d * 1000;
}

Half pass_half(Half a, Nested b, int which)
{
    if (which)
        return b.h;
    return a;
}

v8bf pass_vector(int which, v8bf a, v8bf b)
{
    if (which)
        return b;
    return a;
}
