/* A choice under two conditions: one compare depends on the other, and there is one csel.
 *
 * Why: what a loop hands on (`if (p && q) m |= 4`) waited for a csel of each condition.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: both: \tsubs\t.*\n\t\.inst\t.*\n\tcsel\t
 * NO-MATCH: both: csel(.*\n)*\tcsel
 * NO-MATCH: both: cset|csinc
 * NO-MATCH: either: csel(.*\n)*\tcsel
 * NO-MATCH: either: cset|csinc
 * MATCH: bits: \t.inst\t.*\n\tcsel\t
 * NO-MATCH: bits: cset|csinc
 */
int both(int a, int b, int c, int d, int x, int y)
{
    return a < b ? (c < d ? x : y) : y;
}
int either(int a, int b, int c, int d, int x, int y)
{
    return a < b ? x : (c < d ? x : y);
}
unsigned bits(unsigned l, unsigned r, unsigned m)
{
    if ((l & 1) && (r & 2))
        m |= 4;
    return m;
}
