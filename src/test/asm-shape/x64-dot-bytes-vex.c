/* The 256-bit dot product of bytes on a CPU with AVX-VNNI and no AVX-512 is one instruction, its
 * VEX encoding, which reads an operand from memory.
 *
 * Why: only AVX-512's form was an instruction; here it was clang's recorded code, with its
 * operands and its result in the frame.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx2 -mavxvnni
 * MATCH: half: \{vex\} vpdpbusd\s+%ymm2, %ymm1, %ymm0
 * NO-MATCH: half: \(%rsp\)|vzeroupper|\.byte|zmm
 * MATCH: named: \{vex\} vpdpbusd\s+%ymm2, %ymm1, %ymm0
 * MATCH: folded: \{vex\} vpdpbusd\s+0?\(%rdi\), %ymm1, %ymm0
 */
#include <immintrin.h>
__m256i half(__m256i sums, __m256i x, __m256i y)
{
    return _mm256_dpbusd_epi32(sums, x, y);
}
__m256i named(__m256i sums, __m256i x, __m256i y)
{
    return _mm256_dpbusd_avx_epi32(sums, x, y);
}
__m256i folded(__m256i sums, __m256i x, const __m256i *y)
{
    return _mm256_dpbusd_epi32(sums, x, *y);
}
