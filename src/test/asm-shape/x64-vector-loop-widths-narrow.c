/* -mprefer-vector-width=128 keeps loops on xmm registers.
 *
 * Why: the flag GCC and clang have, for a program whose loops are too short for more.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=znver5 -mprefer-vector-width=128
 * MATCH: sum: vpaddd\s.*%xmm
 * NO-MATCH: sum: [yz]mm
 */
int sum(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s += p[i];
    return s;
}
