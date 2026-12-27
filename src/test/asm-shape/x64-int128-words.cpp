/* An __int128 of a function is its two words in registers.
 *
 * Why: its copies were one 16-byte move behind two 8-byte stores, which the processor
 * cannot forward, and a shift by the constant 64 was the shift by any count: wyhash ran
 * 35 times slower than clang's.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: _Z3mixmm: rsp
 * NO-MATCH: _Z3mixmm: sh[lr]q
 * NO-MATCH: _Z3mixmm: %xmm
 * MATCH: _Z3mixmm: mulq
 * MATCH: _Z6by_anyomi: %cl
 */
typedef unsigned long u64;
static inline void multiply(u64 *a, u64 *b)
{
    unsigned __int128 r = *a;
    r *= *b;
    *a = (u64)r;
    *b = (u64)(r >> 64);
}
u64 mix(u64 a, u64 b)
{
    multiply(&a, &b);
    return a ^ b;
}
u64 by_any(unsigned __int128 x, u64 y, int n)
{
    return (u64)(x >> n) + y;
}
