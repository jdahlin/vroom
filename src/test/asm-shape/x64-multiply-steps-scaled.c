/* An index times 24 that two accesses share is one lea, and the scale by 8 is in both addresses.
 *
 * Why: multiply-steps makes (i * 3) << 3 of the product, and scaled-indexes behind it puts that shift
 * into each address; in the other order the shift is an instruction and a register of its own.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: swap: leaq\s+\(%r[a-z0-9]+,%r[a-z0-9]+,2\)
 * MATCH: swap: movq\s+\(%r[a-z0-9]+,%r[a-z0-9]+,8\), %r
 * MATCH: swap: movq\s+%r[a-z0-9]+, \(%r[a-z0-9]+,%r[a-z0-9]+,8\)
 * NO-MATCH: swap: shlq|imulq|salq
 */
struct triple {
    long first, second, third;
};

long swap(struct triple *p, long i, long with)
{
    long before = p[i].first;
    p[i].first = with;
    return before;
}
