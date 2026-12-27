/* -mstrict-align: bytes are not merged into a store wider than what their address is known to be
 * aligned to, which would trap.
 *
 * Why: merge-stores made one store of eight bytes at a pointer to char.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mstrict-align
 * MATCH: zeros: strb
 * NO-MATCH: zeros: \bstr\s|\bstur\s|strh
 */
void zeros(char *p)
{
    p[0] = 0;
    p[1] = 0;
    p[2] = 0;
    p[3] = 0;
    p[4] = 0;
    p[5] = 0;
    p[6] = 0;
    p[7] = 0;
}
