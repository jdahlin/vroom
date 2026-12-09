/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

void run()
{
    Pair p{1, 2};
    Floats f{1, 2, 3};
    Doubles d{{4, 5, 6, 7}};
    Mixed m{2.5, 3};
    Big b{{8, 9, 10, 11, 12}};
    __int128 w = ((__int128)13 << 64) + 14;
    take(1, p, f, d, m, Empty(), b, w, 1.5L, 15, 16.5);
    take(2, p, f, d, m, Empty(), b, w, 1.5L, 15, 16.5, p, f, d, m, Empty(), b,
         w, 2.5L, 17, 18.5);
}

int main()
{
    run();
    return 0;
}
