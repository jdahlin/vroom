#include <stdio.h>

#include "shared.h"

void takes_empty(void *self, unsigned capacity, Matcher, void *zone, Empty,
                 int x, Pair_of_empty, int y)
{
    printf("%d %u %d %d\n", self == zone, capacity, x, y);
}

long takes_stack(long a, long b, long c, long d, long e, long f, Empty,
                 long h, Matcher, long j)
{
    return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f +
           1000000 * h + 10000000 * j;
}

float takes_mixed(Empty_then_float a, Double_then_empty b, With_empty_base c,
                  Overlapping d, double e)
{
    printf("%g %g %ld %g %g\n", a.value, b.value, c.value, d.value, e);
    return a.value;
}

long takes_many(long a, Many_empty, long c)
{
    return a + c;
}

Empty makes_empty(int *count)
{
    *count += 41;
    return Empty();
}

Double_then_empty makes_double(double value)
{
    Double_then_empty made;
    made.value = value;
    return made;
}

void calls_back()
{
    callee_takes_empty(Matcher(), 9);
}

long takes_leading(Empty_then_pointer a, long b)
{
    return *a.value + b;
}

Empty_then_pointer makes_leading(const long *value)
{
    Empty_then_pointer made;
    made.value = value;
    return made;
}
