#include <stdio.h>

#include "shared.h"

int main()
{
    v4qi a = twice(v4qi{1, 2, 3, 200});
    v2hi b = add(v2hi{1000, -2}, v2hi{3, 4});
    v2qi c = neg(v2qi{5, -6});
    v1si d = inc(7, v1si{35});
    printf("%d %d %d %d %d %d %d %d %d\n", a[0], a[1], a[2], a[3], b[0], b[1],
           c[0], c[1], d[0]);
    printf("%d\n", many(1, 2, 3, 4, 5, 6, 7, 8, v2qi{9, 10}, v4qi{11, 12, 13, 14},
                        v2hi{15, 16}));
}
