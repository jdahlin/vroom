//% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc
/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#include "shared.h"

static void wide(i128 v)
{
    printf("%llx:%llx\n", (unsigned long long)((unsigned __int128)v >> 64),
           (unsigned long long)v);
}

static void half(f16 v)
{
    printf("%g\n", (double)v);
}

void seen_i128(i128 a, int b, i128 c)
{
    wide(a);
    printf("%d\n", b);
    wide(c);
}

void seen_ld(ld a, int b, ld c)
{
    printf("%Lg %d %Lg\n", a, b, c);
}

void seen_f16(f16 a, f16 b)
{
    half(a);
    half(b);
}

f16 give_f16()
{
    return (f16)2.5;
}

int main()
{
    i128 i[5];
    for (int k = 0; k < 5; k++)
        i[k] = ((i128)(k + 1) << 70) + 11 * k;
    for (int w = 0; w < 5; w++)
        wide(pick_i128(w, i[0], 1, i[1], 2, i[2], 3, i[3], i[4]));
    for (int w = 0; w < 4; w++)
        printf("%Lg\n", pick_ld(w, 1.25L, 2, 3.5L, 4, 5, 6, 7, 8, 9.75L,
                                -10.5L));
    for (int w = 0; w < 4; w++)
        half(pick_f16(w, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    for (int w = 0; w < 2; w++) {
        bf16 v = pick_bf16(w, __builtin_bit_cast(bf16, (unsigned short)0x3fc0),
                           __builtin_bit_cast(bf16, (unsigned short)0xc040));
        printf("%x\n", __builtin_bit_cast(unsigned short, v));
    }
    ld l[2] = {1.5L, 100.25L};
    f16 h[2] = {(f16)0.5, (f16)-8};
    forward_all(i, l, h);
    store_halves(h, (f16)42);
    half(h[0]);
    half(h[1]);
    v4si a = {1, -2, 3, 400}, b = {5, 6, -7, 8};
    v4si r = add4(a, b, 3), s = less4(a, b);
    for (int k = 0; k < 4; k++)
        printf("%d %d\n", r[k], s[k]);
    v2si c = {1000, -999}, d = {-3, 5};
    v2si m = mix2(c, d);
    printf("%d %d\n", m[0], m[1]);
    return 0;
}
