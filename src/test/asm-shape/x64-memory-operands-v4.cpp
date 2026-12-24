/* A load that one instruction reads is its memory operand (vir/pass/load-sink.cpp puts it there,
 * arch/x64/vir/folds.cpp folds it), a broadcast load is the operand's {1to16}, and 512-bit values
 * of a function that calls the next with eight of them have zmm16 to zmm31 too.
 *
 * Why: Skia's matrix_4x5 loaded its 20 numbers first, copied each to 16 lanes and then used it:
 * 96 instructions and two spills, now 28 (clang 27).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -march=x86-64-v4 -ffp-contract=off
 * MATCH: _Z3rowDv16_fS_PKf: vfmadd...ps\s+4\(%rdi\)\{1to16\}
 * MATCH: _Z3rowDv16_fS_PKf: vfmadd...ps\s+0?\(%rdi\)\{1to16\}
 * MATCH: _Z3rowDv16_fS_PKf: vbroadcastss\s+8\(%rdi\), %zmm
 * NO-MATCH: _Z3rowDv16_fS_PKf: vmovss|%rsp
 * MATCH: _Z6addendDv16_fS_PKS_: vfmadd213ps\s+0?\(%rdi\), %zmm
 * NO-MATCH: _Z6addendDv16_fS_PKS_: vmovu?p|vmovdq
 * MATCH: _Z5wholeDv16_fS_PKS_: vsubps\s+0?\(%rdi\), %zmm
 * MATCH: _Z8constantDv16_f: vaddps\s+\.LCPI\d+_\d+\(%rip\)\{1to16\}, %zmm0, %zmm0
 * MATCH: _Z6scalarfPKf: mulss\s+4\(%rdi\), %xmm
 * Never: minuend in memory: only the second source can be.
 * NO-MATCH: _Z7minuendDv16_fS_PKS_: vsubps\s+0?\(%rdi\)
 * Never: a number two instructions read is loaded once.
 * NO-MATCH: _Z3twoDv16_fPKf: 1to16
 * MATCH: _Z5stagePvDv16_fS0_S0_S0_S0_S0_S0_S0_: %zmm1[6-9]
 * NO-MATCH: _Z5stagePvDv16_fS0_S0_S0_S0_S0_S0_S0_: %rsp
 */
#include <immintrin.h>
typedef float F __attribute__((vector_size(64)));
static F all(float x)
{
    return (F)_mm512_set1_ps(x);
}
static F mad(F a, F b, F c)
{
    return (F)_mm512_fmadd_ps((__m512)a, (__m512)b, (__m512)c);
}
F row(F r, F g, const float *m)
{
    F a = all(m[0]), b = all(m[1]), c = all(m[2]);
    return mad(r, a, mad(g, b, c));
}
F addend(F a, F b, const F *p)
{
    return mad(a, b, *p);
}
F whole(F a, F b, const F *p)
{
    F x = *p;
    return a * b - x;
}
F minuend(F a, F b, const F *p)
{
    F x = *p;
    return x - a * b;
}
F constant(F a)
{
    return a + 0.5f;
}
float scalar(float a, const float *p)
{
    float x = p[1];
    return (a + a) * x;
}
F two(F a, const float *p)
{
    F x = all(*p);
    return a * x + x;
}
typedef void Next(void *, F, F, F, F, F, F, F, F);
void stage(void *p, F r, F g, F b, F a, F dr, F dg, F db, F da)
{
    F ia = 1.0f - a, ida = 1.0f - da;
    F x = r * ida, y = g * ida, z = b * ida, u = dr * ia, v = dg * ia, w = db * ia;
    F s = r * dr, t = g * dg, q = b * db;
    [[clang::musttail]] return (*(Next **)p)(p, x + u + s, y + v + t, z + w + q, a + da * ia, dr, dg,
                                             db, da);
}
