/* A conversion into a float register does not wait for what the register held.
 *
 * Why: cvtsi2ss, cvtss2sd and sqrtss write the low lane only, so each waited for the last write of
 * its register: in SkBlurMask's ground-truth blur the running sum of the round before, 51% of the
 * time.  xorps in front of them, as clang from -O1; an operation in place waits for its operand
 * anyway.  A byte is converted as signed: no copy to clear the upper half.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -fno-math-errno
 * MATCH: sum: xorps\s+(%xmm\d+), \1\n\s+cvtsi2ssl
 * MATCH: root: xorps\s+(%xmm\d+), \1\n\s+sqrtsd
 * MATCH: wide: xorps\s+(%xmm\d+), \1\n\s+cvtss2sd
 * NO-MATCH: in_place: xorps
 */
float sum(const unsigned char *p, const float *weight, long n)
{
    float total = 0;
    for (long i = 0; i < n; i++)
        total += p[i] * weight[i];
    return total;
}
double root(double a, double b)
{
    return __builtin_sqrt(b) * a + b;
}
double wide(double a, float b)
{
    return (double)b * a + (double)(b * b);
}
double in_place(double a)
{
    return __builtin_sqrt(a);
}
