/* AAPCS64, as clang and GCC have it: a class with an array of no elements is
 * no homogeneous aggregate, so its float is in a general register.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -w
 * MATCH: zero: \t(fmov\ts\d+, w0|.inst\t0x1e27\d+)\n
 * MATCH: flexible: \t(fmov\ts\d+, w0|.inst\t0x1e27\d+)\n
 * NO-MATCH: plain: fmov|0x1e27
 */
struct Zero {
    float a;
    float tail[0];
};
struct Flexible {
    float a;
    float tail[];
};
struct Plain {
    float a;
};
extern "C" {
float zero(Zero x, float y)
{
    return x.a + y;
}
float flexible(Flexible x, float y)
{
    return x.a + y;
}
float plain(Plain x, float y)
{
    return x.a + y;
}
}
