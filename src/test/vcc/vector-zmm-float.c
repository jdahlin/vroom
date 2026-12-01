/* x86-64 with AVX-512: the one-instruction builtins on 16 floats that VIR
   takes (max, min, sqrt, rndscale, fused multiply-add), with operands from
   registers and from memory */
int printf(const char *, ...);

#ifdef __x86_64__
typedef float F __attribute__((vector_size(64)));
static volatile int zero;

/* CPUID leaf 7: EBX bit 16 and 30 */
static int has_avx512f(void)
{
    unsigned a = 7, b, c = 0, d;
    __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return (b >> 16) & (b >> 30) & 1;
}

#define T __attribute__((noinline, target("avx512f,avx512bw,avx512dq,avx512vl")))
T static void maximum(F *r, F *a, F *b)
{
    *r = __builtin_ia32_maxps512(*a, *b, 4);
}
T static void minimum(F *r, F *a, F *b)
{
    *r = __builtin_ia32_minps512(*a, *b, 4);
}
T static void root(F *r, F *a)
{
    *r = __builtin_elementwise_sqrt(*a);
}
T static void down(F *r, F *a)
{
    *r = __builtin_ia32_rndscaleps_mask(*a, 1, *a, (unsigned short)-1, 4);
}
T static void fused(F *r, F *a, F *b, F *c)
{
    *r = __builtin_elementwise_fma(*a, *b, *c);
}
T static void chain(F *r, F *a, F *b, F *c)
{
    F x = *a, y = *b, z = *c;
    for (int i = 0; i < 3; i++) {
        x = __builtin_elementwise_fma(x, y, z);
        y = __builtin_ia32_maxps512(y, x, 4);
        z = __builtin_elementwise_fma(*a, z, y);
    }
    *r = x + y + z;
}

T static int check(void)
{
    F a, b, c, r;
    int bad = 0;
    for (int i = 0; i < 16; i++) {
        a[i] = (float)(i + zero) * 0.75f + 0.5f;
        b[i] = (float)(8 - i + zero) * 1.25f;
        c[i] = (float)(i % 5 + zero);
    }
    maximum(&r, &a, &b);
    for (int i = 0; i < 16; i++)
        bad += r[i] != (a[i] > b[i] ? a[i] : b[i]);
    minimum(&r, &a, &b);
    for (int i = 0; i < 16; i++)
        bad += r[i] != (a[i] < b[i] ? a[i] : b[i]);
    root(&r, &a);
    for (int i = 0; i < 16; i++)
        bad += r[i] * r[i] - a[i] > 0.001f || a[i] - r[i] * r[i] > 0.001f;
    down(&r, &b);
    for (int i = 0; i < 16; i++)
        bad += r[i] != (float)__builtin_floorf(b[i]);
    fused(&r, &a, &b, &c);
    for (int i = 0; i < 16; i++)
        bad += r[i] != a[i] * b[i] + c[i];
    chain(&r, &a, &b, &c);
    for (int i = 0; i < 16; i++) {
        float x = a[i], y = b[i], z = c[i];
        for (int k = 0; k < 3; k++) {
            x = __builtin_fmaf(x, y, z);
            y = y > x ? y : x;
            z = __builtin_fmaf(a[i], z, y);
        }
        bad += r[i] != x + y + z;
    }
    return bad;
}
#endif

int main(void)
{
    int bad = 0;
#ifdef __x86_64__
    if (has_avx512f())
        bad = check();
#endif
    printf("%d wrong lanes\n", bad);
    return bad != 0;
}
