/* y[i] + a * x[i] is added in the product's register, with y[i] from memory.
 *
 * Why: the load was the first operand, whose register the sum is written over, so the product was
 * copied to another one, in the loop of Linpack.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: daxpy: addsd\t0?\(%r\w+,%r\w+,8\), %xmm1
 * NO-TEXT: daxpy: movaps\t%xmm1
 */
void daxpy(long n, double a, const double *x, double *y)
{
    for (long i = 0; i < n; i++)
        y[i] = y[i] + a * x[i];
}
