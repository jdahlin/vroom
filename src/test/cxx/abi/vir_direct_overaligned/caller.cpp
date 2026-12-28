//% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc
/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
/* abi-vflags: -fvir-cxx=only */
#include <stdio.h>

#include "shared.h"

int main()
{
    Own o = {1, 2};
    Member m = {3, 4};
    Big z = {5, 6, 7};
    printf("%ld %ld\n", take_own(1, o, 2), take_member(1, m, 2));
    printf("%ld\n", take_stack(1, 2, 3, 4, 5, 6, 7, o, m, z, 8));
    Big made = make_big(20);
    Own own = make_own(30);
    printf("%ld %ld %ld %ld %ld\n", made.a, made.b, made.c, own.a, own.b);
    Doubles d = {1, 2, 3, 4};
    printf("%g\n", take_doubles(5, d));
    /* 1.5 and 2.5 */
    Half h = {__builtin_bit_cast(__bf16, static_cast<unsigned short>(0x3fc0))};
    Nested n = {
        {__builtin_bit_cast(__bf16, static_cast<unsigned short>(0x4020))}};
    printf("%x %x\n",
           __builtin_bit_cast(unsigned short, pass_half(h, n, 0).v),
           __builtin_bit_cast(unsigned short, pass_half(h, n, 1).v));
    v8bf a, b;
    __builtin_memset(&a, 0, sizeof a);
    unsigned short bits[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    __builtin_memcpy(&b, bits, sizeof b);
    v8bf got = pass_vector(1, a, b);
    __builtin_memcpy(bits, &got, sizeof got);
    printf("%d %d\n", bits[0], bits[7]);
}
