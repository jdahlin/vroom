/* A byte row to which a value is added, at most 255: 16-bit lanes that packuswb clamps, without
 * a comparison, also four bytes at a time, which movd loads and stores without a general register.
 *
 * Why: the coverage that Skia adds to a mask's row (blit_trapezoid_row), some eight bytes long,
 * took 17 instructions for two bytes.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: row: packuswb
 * MATCH: row: movss\t\(%r[a-z0-9]+,%r[a-z0-9]+,1\), %xmm
 * MATCH: row: movss\t%xmm\d+, \(%r[a-z0-9]+,%r[a-z0-9]+,1\)
 * NO-MATCH: row: movq\t%r[a-z0-9]+, %xmm
 * NO-MATCH: row: imull\t\$1,
 * NO-MATCH: row: psubusw
 * MATCH: larger: psubusw
 */
typedef unsigned char u8;
void row(u8 *p, int n, u8 a)
{
    for (int i = 0; i < n; i++) {
        int s = p[i] + a;
        p[i] = s < 255 ? s : 255;
    }
}
void larger(u8 *restrict d, const u8 *restrict a, const u8 *restrict b, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] > b[i] ? a[i] : b[i];
}
