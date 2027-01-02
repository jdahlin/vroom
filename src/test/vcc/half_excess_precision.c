/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* A sum of products of _Float16 or __bf16 is computed in float and rounded once, as clang does on a processor
   without arithmetic of the format ([impl.clang], -ffloat16-excess-precision=standard); an assignment, a cast and
   an argument round. */
__attribute__((noinline)) static _Float16 once(_Float16 a, _Float16 b, _Float16 c)
{
    return a * b - c;
}
__attribute__((noinline)) static _Float16 twice(_Float16 a, _Float16 b, _Float16 c)
{
    _Float16 product = a * b;
    return product - c;
}
__attribute__((noinline)) static _Float16 compound(_Float16 a, _Float16 b, _Float16 c)
{
    c -= a * b;
    return -c;
}
__attribute__((noinline)) static __bf16 brief(__bf16 a, __bf16 b, __bf16 c)
{
    return a * b - c;
}
int main(void)
{
    /* (1 + 2^-10)^2 = 1 + 2^-9 + 2^-20, whose last bit a _Float16 has no room for) */
    _Float16 a = 1 + 0x1p-10f16, c = 1 + 0x1p-9f16;
#if defined __x86_64__ && !defined __AVX512FP16__
    if (once(a, a, c) != 0x1p-20f16 || compound(a, a, c) != 0x1p-20f16)
        return 1;
#else
    if (once(a, a, c) != 0)
        return 1;
#endif
    if (twice(a, a, c) != 0)
        return 2;
    /* (1 + 2^-7)^2 = 1 + 2^-6 + 2^-14) */
    __bf16 d = 1 + 0x1p-7f, e = 1 + 0x1p-6f;
    if ((float)brief(d, d, e) != 0x1p-14f)
        return 3;
    return 0;
}
