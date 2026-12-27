/* A choice by a mask, (t & m) | (e & ~m), is one bit select.
 *
 * Why: Skia's raster pipeline writes every condition as if_then_else(mask, t, e), these four
 * operations and the ones that ~ needs: four instructions and a register of ones for
 * one vpternlogd.  Also the AVX compare, which copied its first operand before overwriting it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx512f -mavx512bw -mavx512vl -mavx512dq
 * MATCH: _Z4pickDv16_fS_: vpternlogd\s+\$(226|184|202)
 * NO-MATCH: _Z4pickDv16_fS_: vpandq|vporq|vpxorq|\$255
 * MATCH: _Z8positiveDv16_f: vpandq
 * NO-MATCH: _Z8positiveDv16_f: vporq|vpternlogd
 * MATCH: _Z7compareDv4_fS_: vcmpps
 * NO-MATCH: _Z7compareDv4_fS_: vmovaps
 */
typedef float F4 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
typedef float F16 __attribute__((vector_size(64)));
typedef int I16 __attribute__((vector_size(64)));
F16 pick(F16 a, F16 b)
{
    I16 c = a <= b;
    return (F16)(((I16)a & c) | ((I16)b & ~c));
}
F16 positive(F16 a)
{
    F16 z{};
    I16 c = z < a;
    return (F16)(((I16)a & c) | ((I16)z & ~c));
}
extern void take(F4, F4, I4);
void compare(F4 a, F4 b)
{
    I4 c = a < b;
    take(a, b, c + c);
}
