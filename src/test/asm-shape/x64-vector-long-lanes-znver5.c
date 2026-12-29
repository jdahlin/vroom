/* Loops of longs on zmm registers have the instruction for each: vpsraq, vpcmpq, vpmaxsq.
 *
 * Why: see x64-vector-long-lanes.c.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=znver5
 * MATCH: shifted: vpsraq\s.*%zmm
 * MATCH: shifted_up: vpsllq\s.*%zmm
 * MATCH: chosen: vpcmpq\s.*%zmm
 * MATCH: largest: vpmaxsq\s.*%zmm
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
