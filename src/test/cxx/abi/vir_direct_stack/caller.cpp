/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

int main()
{
    printf("%ld\n", longs(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11));
    printf("%g\n", doubles(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    printf("%ld\n", narrow(1, 2, 3, 4, 5, 6, 7, 8, 3, true, -5, 7, 200));
    printf("%.1f\n", mixed(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 2,
                           3, 4, 5, 6, 7));
    return 0;
}
