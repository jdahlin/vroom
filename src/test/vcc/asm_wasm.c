/* vcc-requires: os=emscripten */
/* WebAssembly inline assembly: an operand is the number of a local ("r"), the result too, or a
   constant ("i"); by number and by name, integers of both widths and a double. */
#include <stdio.h>

static __attribute__((noinline)) int barrier(int x)
{
    __asm__ volatile("" : "+r"(x) : : "memory");
    return x;
}

static __attribute__((noinline)) int next(int x)
{
    int y;

    __asm__("local.get %1\n\ti32.const 1\n\ti32.add\n\tlocal.set %0"
            : "=r"(y)
            : "r"(x));
    return y;
}

static __attribute__((noinline)) void two(int x, double d, int *a, double *b)
{
    __asm__("local.get %2\n\tlocal.set %[p]\n\tlocal.get %3\n\tf64.const 0x1p1\n\t"
            "f64.mul\n\tlocal.set %1"
            : [p] "=r"(*a), "=r"(*b)
            : "r"(x), "r"(d));
}

static __attribute__((noinline)) long long wide(long long x)
{
    __asm__("local.get %0\n\ti64.const %1\n\ti64.add\n\tlocal.set %0"
            : "+r"(x)
            : "i"(41));
    return x;
}

int main(void)
{
    int a;
    double b;

    __asm__ volatile("nop");
    two(3, 1.5, &a, &b);
    printf("%d %d %d %g %lld\n", barrier(7), next(4), a, b, wide(1LL << 40));
    return 0;
}
