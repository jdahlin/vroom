/*
 * A factor that lives on is not copied for a product with memory: the element is loaded and
 * multiplied by the register, an instruction less.  The loop of Linpack/linpack-pc's daxpy took
 * 1.35 cycles a round on Zen 5 with the copy, and 1.01 without.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: axpy: movss\s+[^\n]*\(%r[^\n]*\n(.*\n)*?\s+mulss\s+%xmm0, %xmm[1-9]
 * NO-TEXT: axpy: movaps
 */
void axpy(float a, const float *restrict x, float *restrict y, long n)
{
    for (long i = 0; i < n; i++)
        y[i] += a * x[i];
}
