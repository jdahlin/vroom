/* A chain of multiplies by a constant that lives in a register: each product is made in the
 * register of the value that dies, with no movaps copy of the constant before it.
 *
 * Why: llvm-test-suite Adobe-C++/loop_unroll at -O1, 1.91x clang's instructions: the unrolled
 * bodies copied the loop constant before every mulsd.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: chain: mulsd\t%xmm0, %xmm3\n\tmulsd\t%xmm0, %xmm3
 */
double chain(const double *p, int n, double k)
{
    double s = 0;
    for (int i = 0; i < n; i++)
        s += (k * (p[i] + 1.5)) * k;
    return s;
}
