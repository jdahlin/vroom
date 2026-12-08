/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

_Complex double twice(_Complex double z)
{
    return __builtin_complex(__real__ z * 2, __imag__ z * 2);
}

_Complex float swap_parts(int a, _Complex float z, _Complex float w)
{
    return __builtin_complex(__imag__ z + a, __real__ w);
}

Holder held(Holder h, double a, double b, double c, double d, double e,
            double f, double g, _Complex double z)
{
    float re = __real__ z;
    float im = __imag__ h.z;
    Holder out = {__builtin_complex(im + re, im), 0};
    out.n = h.n + (int)(a + b + c + d + e + f + g + __imag__ z);
    return out;
}
