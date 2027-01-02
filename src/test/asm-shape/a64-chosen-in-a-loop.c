/* A minimum of integers and a product by additions, each of whose rounds may keep the value: no branch but the loop's.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * NO-MATCH: smallest: \tb\.(lo|hs|hi|ls)\t[^\n]*\n\tmov\t
 * MATCH: smallest: \tcsel\t
 * NO-MATCH: product: \ttbn?z\t
 * MATCH: product: \tcsel\t
 */
unsigned smallest(const unsigned *p, const unsigned *q, unsigned n, unsigned step)
{
    unsigned best = -1u;
    for (unsigned i = 0; i < n; i++) {
        unsigned c = p[i] + q[i * step];
        if (c < best)
            best = c;
    }
    return best;
}

unsigned long product(unsigned long a, unsigned long b, unsigned long mod)
{
    unsigned long sum = 0;
    while (b) {
        if (b & 1) {
            unsigned long left = mod - sum;
            sum = a >= left ? a - left : sum + a;
        }
        unsigned long left = mod - a;
        a = a >= left ? a - left : a + a;
        b >>= 1;
    }
    return sum;
}
