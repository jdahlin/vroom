/* AVX-512 alone does not make a loop 512 bits wide: a CPU without a row of its own in arch/x64/tuning.h
 * gets 256.
 *
 * Why: nobody has timed those CPUs, and some AVX-512 CPUs lower their clock for zmm registers.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4
 * MATCH: sum: vpaddd\s.*%ymm
 * NO-MATCH: sum: zmm
 */
int sum(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s += p[i];
    return s;
}
