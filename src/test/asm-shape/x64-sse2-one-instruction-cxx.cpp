/* x64-sse2-one-instruction.c in C++.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: shift: pslld
 * WITHOUT: shift: pand|cmp|sbb|neg
 * WITH: convert: cvttps2dq
 * WITHOUT: convert: cvttss2si|ucomiss
 * WITH: largest: maxps
 * WITHOUT: largest: ucomiss|cmpltps|xorps|pxor
 * WITH: unordered: cmpnleps
 * WITHOUT: unordered: ucomiss
 * WITH: joined: shufps
 * WITHOUT: joined: movups|movaps|movdqu
 * WITH: nothing_left: pxor
 * WITHOUT: nothing_left: psrlw
 * WITHOUT: same: pshufd
 */
#include <emmintrin.h>
extern "C" {
__m128i shift(__m128i a, int by) { return _mm_slli_epi32(a, by); }
__m128i convert(__m128 a) { return _mm_cvttps_epi32(a); }
__m128 largest(__m128 a, __m128 b) { return _mm_max_ps(a, b); }
__m128 unordered(__m128 a, __m128 b) { return _mm_cmpnle_ps(a, b); }
__m128 joined(__m128 a, __m128 *b) { return _mm_shuffle_ps(a, *b, 0x1b); }
__m128i nothing_left(__m128i a) { return _mm_srli_epi16(a, 16); }
__m128i same(__m128i a) { return _mm_shuffle_epi32(a, 0xe4); }
}
