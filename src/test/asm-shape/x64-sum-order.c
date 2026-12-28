/* The terms of a sum that are there early are added first: a hash's round waits for one addition behind its
 * mixing function, not for three.
 *
 * Why: enc-md5 of the speed suite took 1.2 times the cycles of GCC's build with `f + x + constant + a` in the
 * order of the source, and takes 0.9 times with `f + (a + constant + x)`.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: rounds: 606105819.*\n\taddl\t8\(%r[a-z0-9]+\), %\w+\n\t(addl|leal)\t.*\n\troll\t\$17,
 */
#define F(x, y, z) (z ^ (x & (y ^ z)))
#define ROTATED(x, n) ((x << n) | (x >> (32 - n)))

unsigned rounds(unsigned a, unsigned b, unsigned c, unsigned d, const unsigned *x)
{
    a += F(b, c, d) + x[0] + 0xD76AA478;
    a = ROTATED(a, 7) + b;
    d += F(a, b, c) + x[1] + 0xE8C7B756;
    d = ROTATED(d, 12) + a;
    c += F(d, a, b) + x[2] + 0x242070DB;
    return ROTATED(c, 17) + d;
}
