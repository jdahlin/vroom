/* -O1/-O2: the loop's invariant load address `extra + i * 4` is hoisted with its zero-extension's
 * width (4 bytes).  Clearing the no-overflow flags of every moved instruction made it 1 byte, and
 * the loop bound was read from extra[i & 0xff] (3 instead of 99).  Reproducer: the Alive2
 * feasibility session. */
#include <stdio.h>
#include <stdlib.h>

struct F {
    unsigned *extra;
};

__attribute__((noinline)) unsigned pick(const struct F *f, unsigned i,
                                        unsigned n)
{
    const unsigned *e = f->extra;
    unsigned s = n;

    for (unsigned k = 0; k < (e[i] & 0xffff); k++)
        s = s * 3 + k;
    return s;
}

int main(void)
{
    unsigned *p = calloc(1000, 4);
    struct F f = {p};

    p[300] = 4;
    p[44] = 1;
    printf("%u\n", pick(&f, 300, 1));
    free(p);
    return 0;
}
