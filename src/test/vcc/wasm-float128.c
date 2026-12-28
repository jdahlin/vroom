/* __float128 on WebAssembly, where long double has its format, and the
 * builtins of its name (compiler-rt's divtc3.c) */
/* vcc-requires: os=emscripten */
#include <stdio.h>

static __float128 third(__float128 x)
{
    return __builtin_copysignf128(__builtin_fabsf128(x) / 3, x);
}

int main(void)
{
    volatile __float128 one = -1;
    long double third_ = third(one);

    printf("%d %.25Lf\n", (int)sizeof(__float128), third_);
    printf("%d\n", __builtin_huge_valf128() > one);
    return 0;
}
