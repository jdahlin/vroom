/* delta = src[offsets[0]] is invariant only while no store changes
   offsets[0]; the loop stores offsets[i], so the load of src[offsets[0]]
   must not run in front of the loop with the old offsets[0], which points
   far outside src here (CodeRabbit on #1050). */
#include <stdio.h>

__attribute__((noinline)) static void run(long *out, long *offsets,
                                          const long *src, long n)
{
    for (long i = 0; i < n; i++) {
        offsets[i] = 1;
        out[i] = src[offsets[0]] + i;
    }
}

int main(void)
{
    static long src[4] = {10, 20, 30, 40};
    static long offsets[16];
    static long out[16];
    offsets[0] = 1L << 40; /* a fault if read before the store */
    run(out, offsets, src, 16);
    long sum = 0;
    for (int k = 0; k < 16; k++)
        sum += out[k];
    printf("%ld\n", sum);
    return 0;
}
