#include <stdio.h>

#include "shared.h"

int main()
{
    w2 a = add(w2{5, -7}, w2{(__int128)1 << 70, 3});
    l2 c = scale(l2{1.5L, -2.25L}, 4);
    printf("%ld %ld %ld %ld\n", (long)a[0], (long)(a[0] >> 70), (long)a[1],
           0L);
    printf("%Lg %Lg\n", c[0], c[1]);
    printf("%ld\n", mixed(1, w2{3, (__int128)5 << 64}, 2, l2{0, 7.5L}));
}
