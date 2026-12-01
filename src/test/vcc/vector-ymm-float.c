/* x86-64 with AVX2 and FMA: the one-instruction builtins on 8 floats that VIR
   takes (max, min, sqrt, round, fused multiply-add), operands from registers
   and from memory */
int printf(const char *, ...);

#ifdef __x86_64__
typedef float F __attribute__((vector_size(32)));
static volatile int zero;

/* CPUID leaf 7 EBX bit 5 (AVX2) and leaf 1 ECX bit 12 (FMA) */
static int has_avx2_fma(void)
{
    unsigned a = 7, b, c = 0, d, e = 1, f, g = 0, h;
    __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    __asm__("cpuid" : "+a"(e), "=b"(f), "+c"(g), "=d"(h));
    return ((b >> 5) & 1) && ((g >> 12) & 1);
}

#define T __attribute__((noinline, target("avx2,fma")))
T static void maximum(F *r, F *a, F *b)
{
    *r = __builtin_ia32_maxps256(*a, *b);
}
T static void minimum(F *r, F *a, F *b)
{
    *r = __builtin_ia32_minps256(*a, *b);
}
T static void root(F *r, F *a)
{
    *r = __builtin_elementwise_sqrt(*a);
}
T static void down(F *r, F *a)
{
    *r = __builtin_ia32_roundps256(*a, 9);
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
        y = __builtin_ia32_maxps256(y, x);
        z = __builtin_elementwise_fma(*a, z, y);
    }
    *r = x + y + z;
}

T static int check(void)
{
    F a, b, c, r;
    int bad = 0;
    for (int i = 0; i < 8; i++) {
        a[i] = (float)(i + zero) * 0.75f + 0.5f;
        b[i] = (float)(4 - i + zero) * 1.25f;
        c[i] = (float)(i % 5 + zero);
    }
    maximum(&r, &a, &b);
    for (int i = 0; i < 8; i++)
        bad += r[i] != (a[i] > b[i] ? a[i] : b[i]);
    minimum(&r, &a, &b);
    for (int i = 0; i < 8; i++)
        bad += r[i] != (a[i] < b[i] ? a[i] : b[i]);
    root(&r, &a);
    for (int i = 0; i < 8; i++)
        bad += r[i] * r[i] - a[i] > 0.001f || a[i] - r[i] * r[i] > 0.001f;
    down(&r, &b);
    for (int i = 0; i < 8; i++)
        bad += r[i] != __builtin_floorf(b[i]);
    fused(&r, &a, &b, &c);
    for (int i = 0; i < 8; i++)
        bad += r[i] != a[i] * b[i] + c[i];
    chain(&r, &a, &b, &c);
    for (int i = 0; i < 8; i++) {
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
    if (has_avx2_fma())
        bad = check();
#endif
    printf("%d wrong lanes\n", bad);
    return bad != 0;
}
