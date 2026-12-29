/* -mprefer-vector-width=512 makes loops 512 bits wide on any CPU that has AVX-512BW.
 *
 * Why: a program that knows its CPU says so with the flag GCC and clang have.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v4 -mprefer-vector-width=512
 * MATCH: sum: vpaddd\s.*%zmm
 * NO-MATCH: sum: rsp
 */
int sum(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s += p[i];
    return s;
}
