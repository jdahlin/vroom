/* A zero 256-bit vector is one xor, and an 8-byte load into the low half of a 128-bit vector
 * is not first broadcast to both halves.
 *
 * Why: Stockfish's find_nnz does both every step; zero was a move to a general register, a
 * move to a vector register and a broadcast.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2
 * WITH: zero: vpxor
 * WITHOUT: zero: vpbroadcastq
 * WITHOUT: low: v?shufpd
 */
#include <immintrin.h>
__m256i zero(void) { return _mm256_setzero_si256(); }
__m128i low(const void *p) { return _mm_loadl_epi64((const __m128i *)p); }
