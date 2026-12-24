/* A spilled value read by a multiply, a compare or a sum is read from its slot, when the
 * register of its reload is written again before anything else reads it.
 *
 * Why: the scan of Skia's SkMaskBlurFilter has more values than registers, and loaded its weight
 * and its bounds into registers for one reader each.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: many: xorq\t\d*\(%rsp\), %r
 * MATCH: many: imulq\t\d*\(%rsp\), %r
 */
unsigned long many(const unsigned long *p, unsigned long k)
{
    unsigned long a = p[0] * k, b = p[1] * a, c = p[2] * b, d = p[3] * c, e = p[4] * d,
                  f = p[5] * e, g = p[6] * f, h = p[7] * g, i = p[8] * h, j = p[9] * i,
                  l = p[10] * j, m = p[11] * l, n = p[12] * m, o = p[13] * n, q = p[14] * o,
                  r = p[15] * q, s = p[16] * r, t = p[17] * s;
    unsigned long x = t ^ a;
    x = x * b;
    x = x ^ c;
    x = x * d;
    x = x ^ e;
    x = x * f;
    x = x ^ g;
    x = x * h;
    x = x ^ i;
    x = x * j;
    x = x ^ l;
    x = x * m;
    x = x ^ n;
    x = x * o;
    x = x ^ q;
    x = x * r;
    return x ^ s;
}
