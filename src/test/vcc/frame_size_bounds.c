/* Upper bounds on a function's frame, measured at run time: the distance
   between the stack address a probe sees when called from main and when
   called from inside the function under test.  Guards storage reuse against
   later changes to the walker and the inliner:
   - locals of sibling blocks share storage (the walker frees a block's locals
     at its end), so sixteen 4 KiB buffers in turn take about one;
   - inlined copies of a function with a large local share it, so eight calls
     of a function with a 64 KiB buffer (inlined or not) take about one.
   Each buffer's address escapes, so the storage cannot be removed instead.
   Only when optimizing: at -O0 named locals keep storage of their own, as
   clang's -O0 (VIR slots, 9f88fe669). */
#include <stdio.h>
#include <string.h>

static void *volatile sink;
__attribute__((noinline)) static void keep(void *p) { sink = p; }

__attribute__((noinline)) static unsigned long probe(void)
{
    return (unsigned long)__builtin_frame_address(0);
}

static unsigned long reference;  /* probe() called straight from main */
static unsigned long deepest;    /* the lowest probe() from a test case */

__attribute__((noinline)) static void sample(void)
{
    unsigned long at = probe();

    if (!deepest || at < deepest)
        deepest = at;
}

#define BLOCK(n)                                                               \
    {                                                                          \
        char buf[4096];                                                        \
        memset(buf, n, sizeof buf);                                            \
        keep(buf);                                                             \
        sample();                                                              \
        total += buf[n * 100];                                                 \
    }

__attribute__((noinline)) static int sibling_blocks(void)
{
    int total = 0;
    BLOCK(1) BLOCK(2) BLOCK(3) BLOCK(4) BLOCK(5) BLOCK(6) BLOCK(7) BLOCK(8)
    BLOCK(9) BLOCK(10) BLOCK(11) BLOCK(12) BLOCK(13) BLOCK(14) BLOCK(15)
    BLOCK(16)
    return total;
}

/* external and small, so an inliner may take it at every call */
int big_local(int v);
int big_local(int v)
{
    char buf[65536];

    memset(buf, v, sizeof buf);
    keep(buf);
    sample();
    return buf[v * 1000];
}

__attribute__((noinline)) static int inlined_copies(void)
{
    return big_local(1) + big_local(2) + big_local(3) + big_local(4) +
           big_local(5) + big_local(6) + big_local(7) + big_local(8);
}

static int check(const char *name, unsigned long limit)
{
    unsigned long used = reference - deepest;

#ifndef __OPTIMIZE__
    return 0;
#endif

    if (used > limit) {
        printf("%s: %lu bytes of stack, more than %lu\n", name, used, limit);
        return 1;
    }
    return 0;
}

int main(void)
{
    int bad = 0;

    reference = probe();
    deepest = 0;
    if (sibling_blocks() != 136)
        bad = 1, printf("sibling_blocks: wrong sum\n");
    bad |= check("sibling_blocks", 3 * 4096);
    deepest = 0;
    if (inlined_copies() != 36)
        bad = 1, printf("inlined_copies: wrong sum\n");
    bad |= check("inlined_copies", 65536 + 2 * 4096);
    printf("%s\n", bad ? "FAIL" : "ok");
    return bad;
}
