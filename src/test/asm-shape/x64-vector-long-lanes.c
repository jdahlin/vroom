/* Loops of longs with shifts by a constant, comparisons and the largest are done on ymm registers with AVX2.
 * psraq is AVX-512's: the sign is put in by an exclusive or and a subtraction.
 *
 * Why: they were scalar at every width, one element at a time, where ints were vectorized.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v3
 * MATCH: shifted: vpsrlq\s.*%ymm
 * MATCH: shifted: vpsubq\s.*%ymm
 * MATCH: shifted_up: vpsllq\s.*%ymm
 * MATCH: chosen: vpcmpgtq\s.*%ymm
 * MATCH: largest: vpcmpgtq\s.*%ymm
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
