/* A load that is the first operand of a sum or product goes into the instruction as its memory
 * operand.
 *
 * Why: the result took the load's register, and the other operand was first copied beside it
 * (Misc/himenobmtxpa's sums of products).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: scaled: mulsd\t0?\(%rdi\), %xmm0
 * NO-TEXT: scaled: movaps
 */
double scaled(const double *p, double x)
{
    return *p * x;
}
