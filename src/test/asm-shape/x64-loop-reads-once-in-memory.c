/* A loop with more floating values than registers keeps what it changes in registers and reads
 * what it only reads, once a round, from memory.
 *
 * Why: every register held one of the coefficients when the loop began, so the sum was loaded and
 * stored each round, and each operand read from memory pushed another coefficient out, which the
 * next round loaded again (Misc/flops-8 at -O1: 1.07 of clang's cycles, now 1.00).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * MATCH: sum: addsd\t\d+\(%rsp\), %xmm\d+
 * NO-MATCH: sum: cvtsi2sdq(?:[^\n]*\n)*?\tmovsd\t%xmm\d+, \d+\(%rsp\)
 */
double sum(const double *k, long n, double x)
{
    const double a1 = k[0], a2 = k[1], a3 = k[2], a4 = k[3], a5 = k[4],
                 a6 = k[5], b1 = k[6], b2 = k[7], b3 = k[8], b4 = k[9],
                 b5 = k[10], b6 = k[11], one = k[12];
    double s = 0;
    for (long i = 1; i <= n; i++) {
        const double u = (double)i * x;
        const double w = u * u;
        const double v =
            w * (w * (w * (w * (w * (b6 * w + b5) + b4) + b3) + b2) + b1) + one;
        s = s +
            v * v * u *
                ((((((a6 * w + a5) * w + a4) * w + a3) * w + a2) * w + a1) * w +
                 one);
    }
    return s;
}
