/* Builtins between two widths of vector, compares to a mask register and gathers are one
 * instruction (arch/x64/codegen/simd.cpp, x64_mixed_builtins); a blend by the mask of a
 * compare's lanes is a choice by their bits (arch/x64/vir/operators.cpp).
 *
 * Why: each was a stencil, clang's code in a block of the frame that may use every register:
 * a stage of Skia's pipeline stored and loaded all its live registers around one compare.
 * SkOpts_ml4.cpp at -O1: 34406 -> 24795 instructions (clang 16207).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -march=x86-64-v4
 * MATCH: _Z6chooseDv16_fS_S_S_: vpternlogd\s+\$202,
 * NO-MATCH: _Z6chooseDv16_fS_S_S_: vpcmpd|vpcmpud|vptestmd|kmovw|vblendmps|pushq|\(%rsp\)
 * Never: lanes that are any number.
 * MATCH: _Z13choose_numberDv16_iS_S_: kmovw
 * MATCH: _Z13choose_numberDv16_iS_S_: vpblendmd
 * NO-MATCH: _Z13choose_numberDv16_iS_S_: vpternlogd
 * Never: a mask that leaves some lanes out.
 * MATCH: _Z11choose_partDv16_iS_S_: kmovw
 * NO-MATCH: _Z11choose_partDv16_iS_S_: vpternlogd
 * MATCH: _Z4highDv4_x: vextractf128\s+\$1,
 * NO-MATCH: _Z4highDv4_x: \(%rsp\)|\(%rbp\)|pushq
 * MATCH: _Z6gatherPKfDv8_x: vgatherdps
 * NO-MATCH: _Z6gatherPKfDv8_x: movl\s+\(%r|pushq|\(%rsp\)
 * MATCH: _Z5widenDv4_j: vcvtudq2pd
 * NO-MATCH: _Z5widenDv4_j: vcvtsi2sd|\(%rsp\)
 * MATCH: _Z6narrowDv4_d: vcvttpd2udq
 * NO-MATCH: _Z6narrowDv4_d: vcvttsd2si|\(%rsp\)
 * MATCH: _Z6scaledDv16_f: vmulps
 * NO-MATCH: _Z6scaledDv16_f: vmovss|vbroadcastss
 */
#include <immintrin.h>
typedef float F __attribute__((vector_size(64)));
typedef int I __attribute__((vector_size(64)));
typedef unsigned U4 __attribute__((vector_size(16)));
typedef double D4 __attribute__((vector_size(32)));
F choose(F x, F y, F a, F b)
{
    I c = x < y;
    return (F)_mm512_mask_blend_ps(
        _mm512_test_epi32_mask((__m512i)c, _mm512_set1_epi32((int)0x80000000)), (__m512)b,
        (__m512)a);
}
I choose_number(I x, I a, I b)
{
    return (I)_mm512_mask_blend_epi32(_mm512_test_epi32_mask((__m512i)x, (__m512i)x), (__m512i)b,
                                      (__m512i)a);
}
I choose_part(I x, I a, I b)
{
    I c = x > a;
    return (I)_mm512_mask_blend_epi32(
        _mm512_test_epi32_mask((__m512i)c, _mm512_set1_epi64(0xff)), (__m512i)b, (__m512i)a);
}
__m128i high(__m256i v)
{
    return _mm256_extractf128_si256(v, 1);
}
__m512 gather(const float *p, __m512i at)
{
    return _mm512_i32gather_ps(at, p, 4);
}
D4 widen(U4 v)
{
    return __builtin_convertvector(v, D4);
}
U4 narrow(D4 v)
{
    return __builtin_convertvector(v, U4);
}
F scaled(F v)
{
    return v * (F)_mm512_set1_ps(0.3f);
}
