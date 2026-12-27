/* SSE2 shifts longs and does not order them: pcmpgtq there is an illegal instruction.
 *
 * Why: the loops with a comparison stay scalar on plain x86-64.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64
 * MATCH: shifted: psrlq\s.*%xmm
 * MATCH: shifted_up: psllq\s.*%xmm
 * NO-MATCH: chosen: pcmp
 * NO-MATCH: largest: pcmp
 */
void shifted(long *restrict d, const long *restrict a, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] >> 7;
}

void shifted_up(unsigned long *restrict d, const unsigned long *restrict a, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] << 7;
}

void chosen(long *restrict d, const long *restrict a, const long *restrict b, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] < b[i] ? a[i] : 5;
}

long largest(const long *p, long n)
{
    long s = 0;
    for (long i = 0; i < n; i++)
        s = p[i] > s ? p[i] : s;
    return s;
}
