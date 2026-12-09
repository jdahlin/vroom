/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

int main()
{
    Bits b = bits_make(0x3f80);
    printf("bits %x\n", bits_get(b));
    Halves h = halves_swap({1.5f, 2.5f});
    printf("halves %g %g\n", static_cast<double>(h.a), static_cast<double>(h.b));
    Mixed m = mixed_make(0.5f, -3);
    printf("mixed %g %d\n", static_cast<double>(m.h), m.s);
    printf("sum %g\n", static_cast<double>(mixed_sum(m)));
    return 0;
}
