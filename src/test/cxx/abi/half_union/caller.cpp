//% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc
/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
/* abi-vflags: -fvir-cxx=only */
/* vcc-skip-arm64: the direct builder (-fvir-cxx=only) classifies halves in classes on x86-64 only */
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
    Three t = three_rotate({{1.0f, 2.0f, 3.0f}});
    printf("three %g %g %g\n", static_cast<double>(t.v[0]),
           static_cast<double>(t.v[1]), static_cast<double>(t.v[2]));
    printf("three sum %g\n", static_cast<double>(three_sum(t)));
    Maybe e = maybe_make(3, 4);
    printf("maybe %ld %d\n", maybe_get(e), e.engaged);
    return 0;
}
