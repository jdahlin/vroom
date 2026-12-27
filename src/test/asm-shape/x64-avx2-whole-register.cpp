/* 256-bit builtins that make a mask, a sum or a permutation, and lddqu, are one instruction on registers.
 *
 * Why: each was clang's machine code for it copied into the function (a stencil), its operands and result on the
 * stack: CRoaring's and SIMDCompressionAndIntersection's AVX2 loops ran at half of GCC's speed.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -mavx2
 * MATCH: _Z4signDv4_x: vpmovmskb\s+%ymm
 * NO-MATCH: _Z4signDv4_x: rsp|\.byte
 * MATCH: _Z3sumDv4_xS_: vpsadbw\s+%ymm
 * NO-MATCH: _Z3sumDv4_xS_: rsp|\.byte
 * NO-MATCH: _Z4loadPKDv4_x: rsp|\.byte
 */
#include <immintrin.h>

int sign(__m256i a)
{
    return _mm256_movemask_epi8(a);
}
__m256i sum(__m256i a, __m256i b)
{
    return _mm256_sad_epu8(a, b);
}
__m256i load(const __m256i *p)
{
    return _mm256_lddqu_si256(p);
}
