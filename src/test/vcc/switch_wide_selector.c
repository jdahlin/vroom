/* A switch on a loaded long with cases beyond 32 bits is a chain of compares that each read
   the selector: the load must not become the first compare's memory operand. */
#include <stdio.h>

__attribute__((noinline)) static void init(long *p, const long *from)
{
    *p = *from;
    __asm__ volatile("" : : : "memory");
#if defined(__x86_64__)
    __asm__ volatile("xorl %%eax, %%eax" : : : "rax");
#endif
}

__attribute__((noinline)) static int pick(const long *from)
{
    long x;
    init(&x, from);
    switch (x) {
    case __LONG_MAX__ - 3:
        return 1;
    case __LONG_MAX__ - 2:
        return 2;
    case __LONG_MAX__ - 1:
        return 3;
    case __LONG_MAX__:
        return 4;
    }
    return 0;
}

int main(void)
{
    for (int k = 0; k < 5; k++) {
        long v = 5;
        if (k < 4)
            v = __LONG_MAX__ - 3 + k;
        printf("%d", pick(&v));
    }
    printf("\n");
    return 0;
}
