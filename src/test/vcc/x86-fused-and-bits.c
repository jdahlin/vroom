/* vcc-flags: -ffp-contract=on */
/* The code for a CPU with FMA, BMI and LZCNT against the same without them: fused sums where the
   arithmetic is exact, so that both round alike, in each form and from memory, in loops that carry
   the sum or a factor; the bits of numbers; and a complex product, which is not fused. */
#include <stdio.h>

static int wrong;
#ifdef __x86_64__
typedef unsigned u32;
typedef unsigned long long u64;

#define NEW __attribute__((noinline, target("avx2,fma,bmi,lzcnt")))
#define OLD __attribute__((noinline))

#define BOTH(type, name, parameters, ...)                                      \
    NEW static type name##_new parameters { __VA_ARGS__ }                      \
    OLD static type name##_old parameters { __VA_ARGS__ }
#define CHECK(name, ...)                                                       \
    if (name##_new(__VA_ARGS__) != name##_old(__VA_ARGS__)) {                  \
        printf(#name "\n");                                                    \
        wrong++;                                                               \
    }

BOTH(double, sum, (double a, double b, double c),
     return a * b + c;)
BOTH(double, difference, (double a, double b, double c),
     return a * b - c;)
BOTH(double, from_other, (double a, double b, double c),
     return c - a * b;)
BOTH(double, negated, (double a, double b, double c),
     return -(a * b) - c;)
BOTH(double, square, (double a, double b, double c),
     return a * a + a + b * c;)
BOTH(float, factor_loaded, (const float *p, float b, float c),
     return *p * b + c;)
BOTH(float, addend_loaded, (const float *p, float b, float c),
     return b * c + *p;)
BOTH(double, all_kept, (double a, double b, double c),
     double s = a * b + c;  return (s * a + b) - (s * b - c) + (c - s * a) * s;)
BOTH(double, dot, (const float *p, const float *q, int n),
     double s = 0;  for (int i = 0; i < n; i++) s += (double)p[i] * q[i];  return s;)
BOTH(double, dot_less, (const float *p, const float *q, int n),
     double s = 9;  for (int i = 0; i < n; i++) s = s - (double)p[i] * q[i] + 1;  return s;)
BOTH(double, horner, (const float *p, double x, int n),
     double s = 0;  for (int i = 0; i < n; i++) s = s * x + p[i];  return s;)
BOTH(u64, without, (u64 a, u64 b),
     return a & ~b;)
BOTH(int, any_without, (u64 a, u64 b),
     return (a & ~b) ? 3 : 5;)
BOTH(u32, without_narrow, (u32 a, u32 b),
     return (~a & b) + a;)
BOTH(u64, lowest, (u64 a, u64 b),
     return (a & -a) + b;)
BOTH(int, any_lowest, (u64 a, u64 b),
     return (a & -a) ? (int)b : 7;)
BOTH(u64, up_to_lowest, (u64 a, u64 b),
     return (a ^ (a - 1)) + b;)
BOTH(u64, cleared, (u64 a, u64 b),
     return (a & (a - 1)) + b;)
BOTH(int, zeros, (u64 a, u64 b),
     return __builtin_ctzll(a | 1ull << 63) * 100 + __builtin_clzll(b | 1);)
BOTH(int, zeros_narrow, (u32 a, u32 b),
     return __builtin_ctz(a | 1u << 31) * 100 + __builtin_clz(b | 1);)
BOTH(int, width, (u64 a, u64 b),
     return 63 - __builtin_clzll(a | 1) + (31 ^ __builtin_clz((u32)b | 1));)

NEW static void lanes(float *to, const float *a, const float *b, int n)
{
    for (int i = 0; i < n; i++)
        to[i] = a[i] * b[i] + to[i];
}

/* (1 + e)(1 - e) - 1 * 1: 0 where the products are rounded alike, -e * e where one is fused */
NEW static double complex_real(double _Complex a, double _Complex b)
{
    return __real__(a * b);
}

/* a load that the fma right behind it does not read, and one that it does */
NEW static double load_unread(double *p, double a, double b, double c)
{
    double x = p[0];
    double y = a * b + c;
    p[0] = y;
    return x / y;
}
NEW static float load_unread_narrow(float *p, float a, float b, float c)
{
    float x = p[0];
    float y = c - a * b;
    p[0] = y;
    return x / y;
}

/* what clang keeps as two operations: a statement expression's value, a part of a complex product,
   a product of constants (a * b is 1 - 2^-60, which rounds to 1) */
NEW static double of_statement(double a, double b, double c)
{
    return ({ a * b; }) + c;
}
NEW static double complex_by_real(double _Complex a, double b, double _Complex c)
{
    return __real__(a * b + c) + __imag__(a * b + c);
}
NEW static double of_constants(double c)
{
    return (-0x1.00000004p0) * 0x1.fffffff8p-1 + c;
}

NEW static double of_converted_constants(double c)
{
    return (double)3 * (double)0.1f + (float)0.1 * 7 + c;
}
OLD static double of_converted_constants_apart(double c)
{
    return (double)3 * (double)0.1f + (float)0.1 * 7 + c;
}

static void numbers(void)
{
    static float p[40], q[40], to[40];
    for (int i = 0; i < 40; i++)
        p[i] = (float)(i * 7 % 23 - 11), q[i] = (float)(i * 5 % 17 - 8),
        to[i] = 3;
    for (int a = -9; a < 10; a += 3)
        for (int b = -5; b < 6; b += 2)
            for (int c = -4; c < 5; c++) {
                CHECK(sum, a, b, c)
                CHECK(difference, a, b, c)
                CHECK(from_other, a, b, c)
                CHECK(negated, a, b, c)
                CHECK(square, a, b, c)
                CHECK(all_kept, a, b, c)
                CHECK(factor_loaded, p + a + 9, b, c)
                CHECK(addend_loaded, p + a + 9, b, c)
            }
    for (int n = 0; n <= 40; n++) {
        CHECK(dot, p, q, n)
        CHECK(dot_less, p, q, n)
    }
    for (int n = 0; n <= 10; n++)
        CHECK(horner, p, -3, n)
    lanes(to, p, q, 39);
    for (int i = 0; i < 40; i++)
        if (to[i] != (i < 39 ? p[i] * q[i] + 3 : 3)) {
            printf("lanes %d\n", i);
            wrong++;
        }
    const double e = 0x1p-30;
    if (sum_new(1 + e, 1 - e, -1) != -e * e) {
        printf("a sum is not fused\n");
        wrong++;
    }
    double number = 100;
    float narrow = 100;
    if (load_unread(&number, 2, 3, 4) != 10 || number != 10 ||
        load_unread_narrow(&narrow, 2, 3, 16) != 10 || narrow != 10) {
        printf("a load is lost\n");
        wrong++;
    }
    if (of_statement(1 + e, 1 - e, -1) != 0 ||
        complex_by_real(1 + e + 1.0i * (1 + e), 1 - e, -1 - 1.0i) != 0 ||
        of_constants(1) != 0 ||
        of_converted_constants(1) != of_converted_constants_apart(1)) {
        printf("fused where clang does not\n");
        wrong++;
    }
    if (complex_real(1 + e + 1.0i, 1 - e + 1.0i) != 0) {
        printf("a complex product is fused\n");
        wrong++;
    }
}

static void bits(void)
{
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < 64; j += 3) {
            const u64 a = i ? 0xfedcba9876543211ull << i : 0;
            const u64 b = 0x8000000100000001ull >> j;
            CHECK(any_without, a, a)
            CHECK(without, a, b)
            CHECK(any_without, a, b)
            CHECK(lowest, a, b)
            CHECK(any_lowest, a, b)
            CHECK(up_to_lowest, a, b)
            CHECK(cleared, a, b)
            CHECK(zeros, a, b)
            CHECK(width, a, b)
            CHECK(without_narrow, (u32)a, (u32)b)
            CHECK(zeros_narrow, (u32)a, (u32)b)
        }
}
#endif

int main(void)
{
#ifdef __x86_64__
    if (__builtin_cpu_supports("fma") && __builtin_cpu_supports("avx2") &&
        __builtin_cpu_supports("bmi") && __builtin_cpu_supports("lzcnt")) {
        numbers();
        bits();
    }
#endif
    printf("wrong: %d\n", wrong);
    return wrong != 0;
}
