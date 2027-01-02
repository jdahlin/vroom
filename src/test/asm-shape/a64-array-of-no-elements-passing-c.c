/* C's half of a64-array-of-no-elements-passing.cpp.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * MATCH: zero: \t(fmov\ts\d+, w0|.inst\t0x1e27\d+)\n
 * NO-MATCH: empty: fmov|0x1e27
 */
struct zero {
    float a;
    float tail[0];
};
struct nothing {};
struct empty {
    float a;
    struct nothing tail[2];
};
float zero(struct zero x, float y)
{
    return x.a + y;
}
float empty(struct empty x, float y)
{
    return x.a + y;
}
