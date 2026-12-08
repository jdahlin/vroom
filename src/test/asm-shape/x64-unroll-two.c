/* Stockfish 17.1's NNUE accumulator update (nnue_accumulator.cpp), reduced, with its AVX2
 * intrinsics: 192 rounds of four vector instructions.  The loop runs two rounds per test, as
 * clang's: eight vector instructions between one compare and branch.
 *
 * Why: the counter's add, compare and branch were a third of each round.  unroll-two
 * (vir/pass/unroll-two.cpp) copies the body once more, without the test between the copies,
 * since 192 is even.  Without it the loop has one vpsubw per round.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2
 * MATCH: update: \tvpsubw[^\n]*\n(?:(?!\tj)[^\n]*\n)*\tvpsubw
 */
#include <immintrin.h>

void update(__m256i *restrict out, const __m256i *a, const __m256i *b,
	    const __m256i *c)
{
	for (unsigned i = 0; i < 192; ++i)
		out[i] = _mm256_add_epi16(_mm256_sub_epi16(a[i], b[i]), c[i]);
}
