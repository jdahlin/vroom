/* A vector shifted by whole bytes with a constant count is one instruction.
 *
 * Why: _mm_slli_si128 and _mm_srli_si128 are in every prefix sum of a vector (StreamVByte, simdcomp).
 * Each was 16 bytes loaded and inserted one by one, and simdcomp ran 7.7 times as long as clang's.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: left: pslldq
 * WITHOUT: left: pxor|por|psrldq|movd
 * WITH: right: psrldq
 * WITHOUT: right: pxor|por|pslldq|movd
 * WITH: left_half: pslldq
 * WITHOUT: left_half: pxor|shufps|punpck
 * WITH: right_half: psrldq
 * WITHOUT: right_half: pxor|shufps|punpck
 * WITH: all: pxor
 * WITHOUT: all: pslldq|psrldq|por
 */
#include <emmintrin.h>
__m128i left(__m128i a) { return _mm_slli_si128(a, 4); }
__m128i right(__m128i a) { return _mm_srli_si128(a, 5); }
__m128i left_half(__m128i a) { return _mm_slli_si128(a, 8); }
__m128i right_half(__m128i a) { return _mm_srli_si128(a, 8); }
__m128i all(__m128i a) { return _mm_slli_si128(a, 16); }
