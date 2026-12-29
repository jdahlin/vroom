/* A COFF relocation of adrp has 21 bits for the offset from its symbol: the
 * rest of a larger one is added in code.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: near: \tadrp\tx\d+, bytes\+1000000\n
 * WITHOUT: far: bytes\+
 */
extern char bytes[1 << 24];
char near(void)
{
    return bytes[1000000];
}
char far(void)
{
    return bytes[1 << 21];
}
