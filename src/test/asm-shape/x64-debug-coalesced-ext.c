/* -g: an extension that needs no instruction keeps its variable's location.
 *
 * Why: x's zero extension is already in the register, so nothing is emitted for it; it was
 * taken for a folded value and x had no location.  rbx (byte 83) holds x across the call.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -g
 * MATCH: f: \.byte\t1, 83\n
 */
unsigned long g(unsigned long);
unsigned long f(unsigned a)
{
    unsigned long x = a + 1u;
    g(x);
    return g(x);
}
