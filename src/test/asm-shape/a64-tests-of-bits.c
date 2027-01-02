/* A choice by some bits of a number: tst (ands to no register), and no comparison with 0 behind it.  Perlin noise's
 * gradients, two signs by a bit each, have no branch.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2
 * NO-MATCH: choice: \tcmp
 * NO-MATCH: mask: \tcmp
 * NO-MATCH: gradient: \t(tbz|tbnz|cbz|cbnz|b\.)
 * NO-MATCH: gradient: \tcmp
 */
int choice(unsigned a, unsigned b, int x, int y) { return a & b ? x : y; }
int mask(unsigned a) { return (a & 12) != 0; }
double gradient(int hash, double x, double y)
{
    return ((hash & 1) == 0 ? x : -x) + ((hash & 2) == 0 ? y : -y);
}
