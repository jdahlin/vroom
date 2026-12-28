/* A store to base + index * 4 whose index and value are both reloaded: the value was given the
   register of the index, which the address still read (the lowering asked about the register of
   the product instead).  At -O1 the first store of a round went elsewhere. */
#include <stdio.h>

__attribute__((noinline)) void other(void)
{
    __asm__("");
}

__attribute__((noinline)) void rounds(unsigned *restrict p,
                                      unsigned *restrict q, unsigned k, int i)
{
    for (int z = 0; z < 3; z++) {
        q[6] = k;
        unsigned a = q[i + 1] << 3;
        unsigned b = q[i + 2] << 3;
        unsigned c = q[i + 3] - q[i + 3];
        unsigned d = q[i + 4] << 3;
        unsigned a4 = a & 4;
        other();
        unsigned d3 = d << 3;
        other();
        unsigned ap = a & p[i + 7];
        unsigned b7 = b & 7;
        unsigned cp = c & p[i + 1];
        unsigned dp = d & p[i + 2];
        q[i + 0] = a4;
        q[i + 3] = d3;
        q[i + 4] = ap;
        q[i + 5] = b7;
        q[i + 6] = cp;
        q[i + 7] = dp;
    }
}

int main(void)
{
    static unsigned a[64];

    for (int i = 0; i < 40; i++)
        a[i] = (unsigned)((i * 37 + 11) % 23 + 1);
    rounds(a, a + 20, 3, 2);
    for (int i = 0; i < 40; i++)
        printf("%u ", a[i]);
    puts("");
    return 0;
}
