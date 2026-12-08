/* abi-vflags: -fvir-cxx=only */
/* abi-cxx-x86_64: and natively */
#include <stdio.h>
#include "shared.h"

int main()
{
    int count = 0;
    Pair_of_empty p = make_empty(&count);
    printf("%ld %d\n", take_empty(1, p, 2, Many_empty{}, 3), count);
    printf("%ld\n", take_wide(1, make_int128(2), 3, make_long_double(4), 5));
    return 0;
}
