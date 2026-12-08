/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
/* abi-vflags: -fvir-cxx=only */
#include <stdio.h>

#include "shared.h"

int main()
{
    _Complex double z = twice(__builtin_complex(1.5, 2.5));
    printf("%g %g\n", __real__ z, __imag__ z);
    _Complex float w = swap_parts(1, __builtin_complex(2.0f, 3.0f),
                                  __builtin_complex(4.0f, 5.0f));
    printf("%g %g\n", __real__ w, __imag__ w);
    Holder h = {__builtin_complex(6.0f, 7.0f), 8};
    Holder r = held(h, 1, 2, 3, 4, 5, 6, 7, z);
    printf("%g %g %d\n", __real__ r.z, __imag__ r.z, r.n);
    return 0;
}
