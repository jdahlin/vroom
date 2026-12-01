/* x86-64 with AVX: floating comparisons of 32-byte vectors.  VIR's one
   instruction on the whole vector compared with the wrong predicate (float
   x8 != > >=, double x4 == != <= > >=). */
int printf(const char *, ...);

#ifdef __x86_64__
typedef float F8 __attribute__((vector_size(32)));
typedef double D4 __attribute__((vector_size(32)));
static volatile int zero;
static int bad;

/* CPUID leaf 7: EBX bit 5 */
static int has_avx2(void)
{
    unsigned a = 7, b, c = 0, d;
    __asm__("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return (b >> 5) & 1;
}

#define CASE(V, I, N, name, op)                                                \
    __attribute__((noinline, target("avx2"))) static void name##_do(            \
        I *r, V *a, V *b)                                                      \
    {                                                                          \
        *r = *a op *b;                                                         \
    }                                                                          \
    __attribute__((target("avx2"))) static void name(void)                     \
    {                                                                          \
        V a, b;                                                                \
        I r;                                                                   \
        for (int i = 0; i < N; i++) {                                          \
            a[i] = i + 1 + zero;                                               \
            b[i] = 3 + zero;                                                   \
        }                                                                      \
        name##_do(&r, &a, &b);                                                 \
        for (int i = 0; i < N; i++)                                            \
            if (r[i] != -(a[i] op b[i]))                                       \
                bad++;                                                         \
    }

typedef __typeof__((F8){0} == (F8){0}) I8;
typedef __typeof__((D4){0} == (D4){0}) L4;
CASE(F8, I8, 8, f_eq, ==)
CASE(F8, I8, 8, f_ne, !=)
CASE(F8, I8, 8, f_lt, <)
CASE(F8, I8, 8, f_le, <=)
CASE(F8, I8, 8, f_gt, >)
CASE(F8, I8, 8, f_ge, >=)
CASE(D4, L4, 4, d_eq, ==)
CASE(D4, L4, 4, d_ne, !=)
CASE(D4, L4, 4, d_lt, <)
CASE(D4, L4, 4, d_le, <=)
CASE(D4, L4, 4, d_gt, >)
CASE(D4, L4, 4, d_ge, >=)
#endif

int main(void)
{
#ifdef __x86_64__
    if (!has_avx2()) {
        printf("0 wrong lanes\n");
        return 0;
    }
    f_eq(), f_ne(), f_lt(), f_le(), f_gt(), f_ge();
    d_eq(), d_ne(), d_lt(), d_le(), d_gt(), d_ge();
    printf("%d wrong lanes\n", bad);
    return bad != 0;
#else
    printf("0 wrong lanes\n");
    return 0;
#endif
}
