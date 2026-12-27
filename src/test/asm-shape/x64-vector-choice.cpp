/* A choice by a mask, (t & m) | (e & ~m), is one bit select.
 *
 * Why: Skia's raster pipeline writes every condition as if_then_else(mask, t, e), these four
 * operations and the ones that ~ needs: five instructions and a register of ones, where
 * SSE2 does it in three and a choice against zeros in one.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: _Z4pickDv4_fS_: pxor
 * NO-MATCH: _Z4pickDv4_fS_: pcmpeqd|\tpor
 * TEXT: _Z8positiveDv4_f: pand
 * NO-MATCH: _Z8positiveDv4_f: pcmpeqd|\tpor|pxor.*\n.*pxor
 * MATCH: _Z9two_masksDv4_iS_S_S_: \tpor
 */
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
F4 pick(F4 a, F4 b)
{
    I4 c = a <= b;
    return (F4)(((I4)a & c) | ((I4)b & ~c));
}
F4 positive(F4 a)
{
    F4 z{};
    I4 c = z < a;
    return (F4)(((I4)a & c) | ((I4)z & ~c));
}
I4 two_masks(I4 a, I4 b, I4 m, I4 n)
{
    return (a & m) | (b & ~n);
}
