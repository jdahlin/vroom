/* Calls in cold blocks that save the registers living across them: integers, floats, the result beside them,
   a call without a result while rax holds a value, a variadic one (its floats need rsp aligned), and two in a
   row; from a function without a frame and in front of one's save point. */
#include <stdarg.h>
#include <stdio.h>

static int calls;
static double total;

__attribute__((noinline)) static void spoil(void)
{
    /* every register a call may change */
#ifdef __x86_64__
    __asm__ volatile("xorl %%eax, %%eax\n\tmovl $-1, %%ecx\n\tmovl $-1, %%edx\n\t"
                     "movl $-1, %%esi\n\tmovl $-1, %%edi\n\tmovl $-1, %%r8d\n\t"
                     "movl $-1, %%r9d\n\tmovl $-1, %%r10d\n\tmovl $-1, %%r11d\n\t"
                     "pcmpeqd %%xmm0, %%xmm0\n\tpcmpeqd %%xmm1, %%xmm1\n\t"
                     "pcmpeqd %%xmm2, %%xmm2\n\tpcmpeqd %%xmm3, %%xmm3"
                     :
                     :
                     : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10",
                       "r11", "xmm0", "xmm1", "xmm2", "xmm3", "memory");
#endif
    calls++;
}
__attribute__((noinline)) static long twice(long x)
{
    spoil();
    return 2 * x;
}
__attribute__((noinline)) static void sum(int n, ...)
{
    char text[64];
    va_list ap;

    va_start(ap, n);
    for (int i = 0; i < n; i++)
        total += va_arg(ap, double);
    va_end(ap);
    /* (the C library stores floats aligned to 16) */
    snprintf(text, sizeof text, "%.2f", total);
    spoil();
}

__attribute__((noinline)) static long integers(long a, long b, long c, long *p)
{
    long r = a * b + c;

    if (__builtin_expect(a < 0, 0))
        r += twice(b) + c;
    p[0] += r;
    return r ^ a ^ b;
}
__attribute__((noinline)) static double floats(double x, double y, int n)
{
    double r = x * y;

    if (__builtin_expect(n < 0, 0)) {
        sum(2, x, r);
        spoil();
        r += n;
    }
    return r + x - y;
}
__attribute__((noinline)) static long none(long a, long b)
{
    long r = a + 7 * b;

    if (__builtin_expect(b == 0, 0))
        spoil();
    return r;
}
__attribute__((noinline)) static long late(long a, long b)
{
    long r = a - b;

    if (__builtin_expect(a == 5, 0))
        spoil();
    if (a < 10)
        return r;
    r += twice(b);
    return r * twice(r) + a;
}

int main(void)
{
    long cell = 0, r = 0;
    double f = 0;

    for (long i = -3; i < 13; i++) {
        r = 31 * r + integers(i, i + 2, 3 - i, &cell);
        r = 31 * r + none(i, i % 3);
        r = 31 * r + late(i, 2 * i + 1);
        f = f / 2 + floats((double)i, 1.5, (int)i);
    }
    printf("%ld %ld %.6f %.2f %d\n", r, cell, f, total, calls);
    return 0;
}
