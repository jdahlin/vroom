#include "shared.h"

v4qi twice(v4qi v) { return v + v; }
v2hi add(v2hi a, v2hi b) { return a + b; }
v2qi neg(v2qi v) { return -v; }
v1si inc(int n, v1si v) { return v + n; }

int many(long a, long b, long c, long d, long e, long f, long g, long h,
         v2qi i, v4qi j, v2hi k)
{
    return static_cast<int>(a + b + c + d + e + f + g + h) + i[0] * 100 +
           i[1] * 1000 + j[3] * 10000 + k[1] * 100000;
}
