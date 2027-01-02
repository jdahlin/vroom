/* What reads the low half of a 64-bit number reads 32 bits of it, whatever is above: compares, tests of a
 * bit, carries, sums with a shift and stores. */
#include <stdio.h>

typedef unsigned long long u64;

__attribute__((noinline)) int less(u64 a, u64 b)
{
    return (int)a < (int)b;
}
__attribute__((noinline)) int is_zero(u64 a)
{
    if ((unsigned)a)
        return 3;
    return 4;
}
__attribute__((noinline)) int high_bit_alone(u64 a)
{
    if ((unsigned)(a & 0xff00000000ull))
        return 1;
    return 2;
}
__attribute__((noinline)) int masked(u64 a)
{
    if ((unsigned)(a & 0x1f0000000full))
        return 1;
    return 2;
}
__attribute__((noinline)) int carry(u64 a, u64 b)
{
    const u64 s = a + b;
    return (unsigned)s < (unsigned)a;
}
__attribute__((noinline)) int both(u64 a, u64 b)
{
    if ((int)a == 5 && (int)b > 7)
        return 1;
    return 0;
}
__attribute__((noinline)) unsigned shifted(u64 a, u64 b)
{
    return (unsigned)(a << 33) + (unsigned)(b >> 30);
}
__attribute__((noinline)) u64 widened(u64 a, unsigned b)
{
    return (u64)((unsigned)a + b) + (u64)(unsigned)(a * 3);
}
__attribute__((noinline)) int negative(u64 a)
{
    if ((int)a < 0)
        return 1;
    return 0;
}
__attribute__((noinline)) void store(unsigned *p, u64 a)
{
    p[0] = (unsigned)a;
    p[1] = (unsigned)(a >> 32);
}
__attribute__((noinline)) long count(const int *a, int n, int m)
{
    long s = 0;

    for (int i = -3; i < n; i++) {
        s += a[i + 3] * i;
        if (i == m)
            s ^= i;
    }
    return s;
}

int main(void)
{
    const u64 high = 0x7700000000ull;
    static const int a[] = {1, 2, 3, 4, 5, 6, 7, 8};
    unsigned p[2];

    printf("%d %d\n", less(high | 1, 2), less(1, high | 0xffffffffu));
    printf("%d %d\n", is_zero(high), is_zero(high | 1));
    printf("%d %d %d\n", high_bit_alone(high), masked(high), masked(high | 8));
    printf("%d %d\n", carry(high | 0xffffffffu, 1), carry(high | 5, high | 6));
    printf("%d %d\n", both(high | 5, high | 8), both(high | 5, high | 7));
    printf("%u\n", shifted(high | 9, high | 0xc0000000u));
    printf("%llu\n", widened(high | 0xffffffffu, 2));
    printf("%d %d\n", negative(high), negative(high | 0x80000000u));
    store(p, high | 12);
    printf("%u %u\n", p[0], p[1]);
    printf("%ld %ld\n", count(a, 5, -2), count(a, 0, 9));
    return 0;
}
