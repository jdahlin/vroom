/* A 256-bit gather is one instruction in C++ too (arch/x64/codegen/simd.cpp, x64_gather_code), by
 * its mask; of every lane when the mask is all ones (arch/x64/vir/operators.cpp).
 *
 * Why: C++ made a stencil of it, clang's code in a block of the frame that may use every
 * register.  A gather stage of Skia's pipeline stored and loaded all its live registers around
 * the one instruction, and with a frame it could not jump to the next stage.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -std=c++20 -mavx2 -mfma
 * MATCH: stage: vgatherdps\s+%ymm\d+, \(%rdi,%ymm0,4\)
 * MATCH: stage: jmp\s+\*?(next|%r)|jmp\s+next
 * NO-MATCH: stage: \(%rsp\)|\(%rbp\)|pushq|subq|call|vblendv|vcmp
 * MATCH: words: vpgatherdd
 * NO-MATCH: words: \(%rsp\)|pushq|vblendv
 * MATCH: quads: vgatherdpd\s+%ymm\d+, \(%rdi,%xmm0,8\)
 * NO-MATCH: quads: \(%rsp\)|pushq|vblendv
 * MATCH: longs: vpgatherdq\s+%ymm\d+, \(%rdi,%xmm0,2\)
 * NO-MATCH: longs: \(%rsp\)|pushq|vblendv
 * Never: a mask of any value leaves lanes out, which are the source's.
 * MATCH: some: vgatherdps
 * MATCH: some: vblendvps
 * NO-MATCH: some: \(%rsp\)|pushq
 * MATCH: some_quads: vgatherdpd
 * MATCH: some_quads: vblendvpd
 * NO-MATCH: some_quads: \(%rsp\)|pushq
 */
#include <immintrin.h>
extern "C" {
void next(const float *p, __m256 x, __m256 y, __m256 z);
void stage(const float *p, __m256i at, __m256 y, __m256 z)
{
    return next(p, _mm256_i32gather_ps(p, at, 4), y, z);
}
__m256i words(const int *p, __m256i at)
{
    return _mm256_i32gather_epi32(p, at, 4);
}
__m256d quads(const double *p, __m128i at)
{
    return _mm256_i32gather_pd(p, at, 8);
}
__m256i longs(const long long *p, __m128i at)
{
    return _mm256_i32gather_epi64(p, at, 2);
}
__m256 some(const float *p, __m256i at, __m256 other, __m256 mask)
{
    return _mm256_mask_i32gather_ps(other, p, at, mask, 4);
}
__m256d some_quads(const double *p, __m128i at, __m256d other, __m256d mask)
{
    return _mm256_mask_i32gather_pd(other, p, at, mask, 8);
}
}
