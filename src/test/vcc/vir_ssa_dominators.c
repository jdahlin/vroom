/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* VIR's SSA in a function of thousands of blocks, where parameters are placed by the
   dominance frontiers (codegen/vir/ssa-dominators.cpp): values that live across every block,
   definitions on one arm only, loops, a goto into a loop and struct fields promoted to
   variables.  Walking the CFG per read made this blocks x variables. */
#include <stdio.h>

struct pair {
    long a, b;
};

__attribute__((noinline)) static int bit(unsigned seed, int i)
{
    return (seed >> (i % 31)) & 1;
}

#define STEP(i)                                                                \
    long v##i = (i) * 7 + seed;                                                \
    struct pair p##i = {(i), 2 * (i)};                                         \
    if (bit(seed, i)) {                                                        \
        total += v##i;                                                         \
        p##i.a += total;                                                       \
    } else if (bit(seed, i + 1)) {                                             \
        last = (i);                                                            \
        p##i.b ^= last;                                                        \
    }                                                                          \
    for (int k = 0; k < bit(seed, i + 2) + 1; k++)                             \
        total += k + last;
#define USE(i) total = total * 31 + v##i + p##i.a * 3 + p##i.b;

#define R4(M, p) M(p##0) M(p##1) M(p##2) M(p##3)
#define R16(M, p) R4(M, p##0) R4(M, p##1) R4(M, p##2) R4(M, p##3)
#define R64(M, p) R16(M, p##0) R16(M, p##1) R16(M, p##2) R16(M, p##3)
#define R256(M) R64(M, 1) R64(M, 2) R64(M, 3) R64(M, 4)

static unsigned long run(unsigned seed)
{
    unsigned long total = seed;
    long last = -1;
    int spin = 3;

    R256(STEP)
    if (bit(seed, 5))
        goto inside; /* an irreducible loop */
    while (spin > 0) {
        total += 11;
    inside:
        last += total & 15;
        spin--;
    }
    R256(USE)
    return total + (unsigned long)last;
}

int main(void)
{
    static const unsigned seeds[] = {0, 1, 0x5a5a5a5au, 0x12345678u,
                                     0xffffffffu};

    for (unsigned i = 0; i < sizeof seeds / sizeof *seeds; i++)
        printf("%lu\n", run(seeds[i]));
    return 0;
}
