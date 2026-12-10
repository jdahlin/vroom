/* -O0: a double read once from its slot by addsd, subsd, mulsd or divsd is that instruction's
 * memory operand (mulsd -8(%rbp), %xmm0), as clang, not a movsd into a second register first.
 *
 * Why: llvm-test-suite Misc-C++ mandel-text (1.14 of clang's instructions), and the flops-N.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: square_sum: \tmulsd\t-\d+\(%rbp\), %xmm0
 * TEXT: square_sum: \taddsd\t-\d+\(%rbp\), %xmm0
 * NO-TEXT: square_sum: %xmm1, %xmm0
 */
double square_sum(double a, double b)
{
    double a2 = a * a;
    double b2 = b * b;
    return a2 + b2;
}
