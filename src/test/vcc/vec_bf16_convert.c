/*% skip when=os:emscripten why=_Float16 and __bf16 are not supported on WebAssembly, in clang and in vcc */
/* __builtin_convertvector of __bf16 lanes was done as _Float16's (vcvtps2ph and
   vcvtph2ps) where the function has F16C */
int printf(const char *, ...);
#ifdef __x86_64__
#define TARGET __attribute__((target("avx2,f16c")))
#else
#define TARGET
#endif
typedef __bf16 B8 __attribute__((vector_size(16)));
typedef __bf16 B16 __attribute__((vector_size(32)));
typedef float F8 __attribute__((vector_size(32)));
typedef float F16 __attribute__((vector_size(64)));

TARGET int main(void)
{
    volatile float k = 2;
    F8 x = {1.5f, -k, 3, 4, 5, 6, 7, 8};
    F16 y = {1.5f, -k, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    B8 a = __builtin_convertvector(x, B8);
    B16 b = __builtin_convertvector(y, B16);
    F8 a2 = __builtin_convertvector(a, F8);
    F16 b2 = __builtin_convertvector(b, F16);

    for (int i = 0; i < 8; i++)
        printf("%g/%g ", (double)a[i], (double)a2[i]);
    for (int i = 0; i < 16; i++)
        printf("%g/%g ", (double)b[i], (double)b2[i]);
    printf("\n");
    return 0;
}
