/* On Windows a float constant is made in a register: a function has no constant pool there.
 *
 * Why: sums, products and compares read their constant from .LCPI<function>_<n>(%rip) themselves
 * since "x86-64 reads float constants in place", on Windows too, where nothing defines that label.
 *
 * TARGET: x86_64-w64-mingw32
 * LEVEL: -O0
 * LEVEL: -O1
 * LEVEL: -O2
 * MATCH: sum: addsd\t%xmm\d+, %xmm\d+\n
 * MATCH: product: mulss\t%xmm\d+, %xmm\d+\n
 * NO-MATCH: sum: LCPI
 * NO-MATCH: product: LCPI
 * NO-MATCH: above: LCPI
 */
double sum(double x)
{
    return x + 3.25;
}

float product(float x)
{
    return x * 1.5f;
}

int above(double x)
{
    return x > 7.5;
}
