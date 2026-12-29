/* Zen 5 does a loop of 32- or 64-bit lanes on zmm registers (loop_vector_bytes in arch/x64/tuning.h) and what
 * they leave over on ymm registers.
 *
 * Why: its load, store and arithmetic units are 512 bits wide: see x64-vector-loop-widths.c.  The CPUs nobody
 * has timed stay at 256 bits (x64-vector-loop-widths-v4.c).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=znver5 -ffp-contract=on
 * MATCH: axpy: vfmadd\d+ps\s.*%zmm
 * MATCH: axpy: vfmadd\d+ps\s.*%ymm
 * MATCH: sum: vpaddd\s.*%zmm\d+, %zmm
 * MATCH: largest: vpmaxsd\s.*%zmm
 * MATCH: chosen: vpcmpd\s.*%zmm.*%k
 * MATCH: backward: vpermq\s.*%zmm
 */
void axpy(float *restrict y, const float *restrict x, float a, long n)
{
    for (long i = 0; i < n; i++)
        y[i] = a * x[i] + y[i];
}

int sum(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s += p[i];
    return s;
}

int largest(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s = p[i] > s ? p[i] : s;
    return s;
}

void chosen(int *restrict d, const int *restrict a, const int *restrict b, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] < b[i] ? a[i] : 5;
}

void backward(double *restrict d, const double *restrict a, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[n - 1 - i];
}

void bytes(unsigned char *restrict d, const unsigned char *restrict a, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] + 1;
}
