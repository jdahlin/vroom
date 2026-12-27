/* In C, a masked store, bytes widened to dwords, the unsigned minimum of words and their comparison are the
 * instructions for them.
 *
 * Why: the store was a stencil through the stack, and the others went lane by lane (about 200 instructions a minimum):
 * CRoaring's to_array and or_successive ran 5 to 6 times slower than with GCC.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mavx512f -mavx512bw
 * MATCH: stored: vmovdqu32\s+%zmm\d+, \(%rdi\)\{%k1\}
 * NO-MATCH: stored: rsp
 * MATCH: widened: vpmovzxbd\s+%xmm\d+, %zmm
 * NO-MATCH: widened: rsp|movzbl
 * MATCH: least: vpminuw
 * NO-MATCH: least: rsp|movzwl|vpxor
 * MATCH: below: vpcmpgtw
 * NO-MATCH: below: rsp|movzwl
 */
#include <immintrin.h>

typedef unsigned short Words __attribute__((vector_size(64)));

void stored(int *p, __mmask16 m, __m512i v)
{
    _mm512_mask_storeu_epi32(p, m, v);
}
__m512i widened(__m128i v)
{
    return _mm512_cvtepu8_epi32(v);
}
__m512i least(__m512i a, __m512i b)
{
    return _mm512_min_epu16(a, b);
}
Words below(Words a, Words b)
{
    return (Words)(a < b);
}
