/* A loop of 32- or 64-bit lanes is done on whole ymm registers where there is AVX2, and what they leave
 * over on xmm registers.  An operation no ymm instruction has keeps the loop on xmm registers.
 *
 * Why: on Zen 5 a * x[i] + y[i] over 2048 floats took 0.78 cycles for 16 bytes on xmm registers, 0.39 on ymm
 * and 0.24 on zmm registers, and LINPACK's elimination loop is this one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -march=x86-64-v3 -ffp-contract=on
 * MATCH: axpy: vfmadd\d+ps\s.*%ymm
 * MATCH: axpy: vfmadd\d+ps\s.*%xmm
 * NO-MATCH: axpy: zmm
 * MATCH: sum: vpaddd\s.*%ymm\d+, %ymm
 * MATCH: largest: vpmaxsd\s.*%ymm
 * MATCH: chosen: vpcmpgtd\s.*%ymm
 * MATCH: backward: vpermq\s.*%ymm
 * NO-MATCH: bytes: ymm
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
