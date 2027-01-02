/* A vector is loaded through [base, index] and [base, #offset], and fmla adds into the register
 * that the addend was loaded into.
 *
 * Why: streamvbyte, simdcomp and every vectorized loop had an addition in front of each access, and two
 * moves around each fmla.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: third: \tldr\tq0, \[x0, #32\]
 * MATCH: any: 0x3ce17800
 * NO-MATCH: any: \t(add|stp)
 * MATCH: sums: 0x4e2\wcc
 * NO-MATCH: sums: 0x4ea\w1c
 */
typedef float Four __attribute__((vector_size(16)));

Four third(const Four *p)
{
    return p[2];
}
Four any(const Four *p, long i)
{
    return p[i];
}
void sums(float *restrict a, const float *restrict b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] += b[i] * 3;
}
