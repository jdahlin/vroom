/* AVX-512 builtins with a mask, and those of three operands, are one instruction on registers.
 *
 * Why: each was clang's machine code for it copied into the function (a stencil), which reads its operands from the
 * stack and writes its result there: simdutf and simdjson ran 6 to 27 times slower than with GCC.
 * And simdjson's 64-parameter always_inline wrappers stayed calls once their caller had 40000 instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -mavx512f -mavx512bw -mavx512vl -mavx512dq -mavx512vbmi -mavx512vbmi2
 * MATCH: _Z5belowDv8_xS_: vpcmp(ltub|ub\s+\$1,).*\n\s+kmovq
 * NO-MATCH: _Z5belowDv8_xS_: rsp|\.byte
 * MATCH: _Z5mixedDv8_xS_S_: vpternlogd\s+\$106
 * NO-MATCH: _Z5mixedDv8_xS_S_: rsp|vzeroupper|\.byte
 * MATCH: _Z6packedyDv8_x: vpcompressb
 * NO-MATCH: _Z6packedyDv8_x: rsp|vzeroupper|\.byte
 * MATCH: _Z7shiftedy: shlq
 * NO-MATCH: _Z7shiftedy: rsp|kshift|\.byte
 */
#include <immintrin.h>

unsigned long long below(__m512i a, __m512i b)
{
    return _mm512_cmplt_epu8_mask(a, b);
}
__m512i mixed(__m512i a, __m512i b, __m512i c)
{
    return _mm512_ternarylogic_epi32(a, b, c, 0x6a);
}
__m512i packed(unsigned long long m, __m512i a)
{
    return _mm512_maskz_compress_epi8(m, a);
}
unsigned long long shifted(unsigned long long m)
{
    return _kshiftli_mask64(m, 5);
}
