/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

long take_empty(long a, Pair_of_empty, long c, Many_empty, long e)
{
    return a + 10 * c + 100 * e;
}

Pair_of_empty make_empty(int *count)
{
    ++*count;
    return {};
}

long take_wide(long a, Int128_holder b, long c, Long_double_holder d, long e)
{
    return a + 10 * static_cast<long>(b.v) + 100 * c +
           1000 * static_cast<long>(d.v) + 10000 * e;
}

Int128_holder make_int128(long v)
{
    return {v};
}

Long_double_holder make_long_double(long v)
{
    return {static_cast<long double>(v)};
}
