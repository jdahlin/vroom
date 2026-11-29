#include "shared.h"

long Zone::member(long x)
{
    clobber();
    return base + x;
}
long Zone::defined_later(long x)
{
    clobber();
    return base - x;
}
long Zone::fixed()
{
    clobber();
    return 5;
}
long Zone::dynamic()
{
    clobber();
    return base * 3;
}

template struct Pool<long>;
template long twice<int>(int);

long space::work(long x)
{
    clobber();
    return x + 1;
}

long standard_syntax(long x)
{
    clobber();
    return x + 2;
}
