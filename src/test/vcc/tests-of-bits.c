/* a test of `a & b` against 0 by every comparison, for a choice, a number and a branch (arm64 takes the flags from
   ands, whose carry is not that of a comparison with 0), and floats negated by bits */
#include <stdio.h>

#define ALL(X) X(eq, ==) X(ne, !=) X(lt, <) X(le, <=) X(gt, >) X(ge, >=)
#define TEST(name, op)                                                                                   \
    __attribute__((noinline)) static int s_##name(int a, int b, int x, int y)                             \
    { return (a & b) op 0 ? x : y; }                                                                      \
    __attribute__((noinline)) static int u_##name(unsigned a, unsigned b, int x, int y)                   \
    { return (a & b) op 0 ? x : y; }                                                                      \
    __attribute__((noinline)) static long l_##name(long long a, long long b, long x, long y)              \
    { return (a & b) op 0 ? x + 1 : y; }                                                                  \
    __attribute__((noinline)) static int k_##name(int a, int *kept)                                       \
    { int bits = a & 0x80000070; *kept = bits; return bits op 0; }                                         \
    __attribute__((noinline)) static double f_##name(int a, int b, double x)                              \
    { return ((a & b) op 0 ? x : -x) + ((a & 2) op 0 ? -x : x) * 4; }                                      \
    __attribute__((noinline)) static int two_##name(int a, int b, int x, int y)                           \
    { int bits = a & b; int r = bits op 0 ? x : y; return r + (bits < 0) + 2 * ((unsigned)bits > 0u); }
ALL(TEST)

int main(void)
{
    static const int values[] = {0, 1, 2, 3, 0x70, -1, -2, (int)0x80000000, 0x7fffffff, (int)0x80000010};
    enum { COUNT = sizeof values / sizeof *values };
    int bad = 0;
    for (int i = 0; i < COUNT; i++)
        for (int j = 0; j < COUNT; j++) {
            const int a = values[i], b = values[j];
            const volatile int both = a & b, bits = a & 0x80000070, second = a & 2;
            const volatile unsigned whole = (unsigned)both;
            const volatile long long wide = (long long)a & b;
#define CHECK(name, op)                                                                                  \
            {                                                                                            \
                int kept;                                                                                \
                bad += s_##name(a, b, 5, 9) != (both op 0 ? 5 : 9);                                      \
                bad += u_##name((unsigned)a, (unsigned)b, 5, 9) != (whole op 0 ? 5 : 9);                 \
                bad += l_##name(a, b, 5, 9) != (wide op 0 ? 6 : 9);                                      \
                bad += k_##name(a, &kept) != (bits op 0) || kept != bits;                                \
                bad += f_##name(a, b, 1.5) != (both op 0 ? 1.5 : -1.5) + (second op 0 ? -6.0 : 6.0);     \
                bad += two_##name(a, b, 5, 9) != (both op 0 ? 5 : 9) + (both < 0) + 2 * (both != 0);     \
            }
            ALL(CHECK)
        }
    if (bad)
        printf("%d wrong\n", bad);
    return bad != 0;
}
