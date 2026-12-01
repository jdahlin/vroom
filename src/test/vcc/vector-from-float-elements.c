/* A vector filled lane by lane with floats and then used whole.  With AVX2,
   VIR built the 32-byte one from the values and truncated the floats as if
   they were integers: lanes 1-7 came out zero. */
int printf(const char *, ...);

#ifdef __x86_64__
typedef float F8 __attribute__((vector_size(32)));
typedef double D4 __attribute__((vector_size(32)));
static volatile int zero;

/* CPUID leaf 7: EBX bit 5 */
static int has_avx2(void)
{
    unsigned a = 7, b, c = 0, d;
    __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return (b >> 5) & 1;
}

__attribute__((noinline, target("avx2"))) static void same(F8 *r, float x)
{
    F8 s;
    s[0] = x, s[1] = x, s[2] = x, s[3] = x;
    s[4] = x, s[5] = x, s[6] = x, s[7] = x;
    *r = s;
}

__attribute__((noinline, target("avx2"))) static void each(F8 *r, float x)
{
    F8 s = {x, x + 1, x + 2, x + 3, x + 4, x + 5, x + 6, x + 7};
    *r = s;
}

__attribute__((noinline, target("avx2"))) static void doubles(D4 *r, double x)
{
    D4 s = {x, x + 1, x + 2, x + 3};
    *r = s;
}
#endif

int main(void)
{
    int bad = 0;
#ifdef __x86_64__
    if (has_avx2()) {
        F8 a, b;
        D4 d;
        same(&a, 3 + zero);
        each(&b, 3 + zero);
        doubles(&d, 3 + zero);
        for (int i = 0; i < 8; i++)
            bad += (a[i] != 3) + (b[i] != 3 + i);
        for (int i = 0; i < 4; i++)
            bad += d[i] != 3 + i;
    }
#endif
    printf("%d wrong lanes\n", bad);
    return bad != 0;
}
