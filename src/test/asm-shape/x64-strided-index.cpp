/* p[i * stride + k], with a stride that is not known, has no multiplication and no extension in its loop: the index is a
 * counter of 64 bits that grows by the stride.  (The product that is left is the first value's, behind the vector loop
 * for a stride of 1.)
 *
 * Why: tramp3d-v4 walks its fields so, and ran a tenth more instructions for it.  Matrix codes whose shape is known at run
 * time, and BLAS's increments, do too.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: total: \timulq\t[^\n]*\n\taddsd
 * MATCH: total: \tleaq\t\(%r[a-z0-9]+,%rdx,1\), %r[a-z0-9]+\n[^\n]*\n\taddsd
 */
extern "C" double total(const double *p, int n, int stride, int k)
{
    double sum = 0;

    for (int i = 0; i < n; i++)
        sum += p[i * stride + k];
    return sum;
}
