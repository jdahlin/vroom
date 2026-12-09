#include "shared.h"

w2 add(w2 a, w2 b) { return a + b + (w2){1, 1}; }
l2 scale(l2 v, int n) { return v * (l2){1.0L * n, 2.0L * n}; }
long mixed(long a, w2 v, long b, l2 l)
{
    return a + (long)v[0] * 10 + (long)(v[1] >> 64) + b * 100 + (long)l[1];
}
