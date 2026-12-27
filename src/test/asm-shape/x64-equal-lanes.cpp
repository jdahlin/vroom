/* A vector whose lanes are all given as one scalar is that scalar's splat (vir/pass/lane-moves.cpp).
 *
 * Why: _mm_set1_epi32 is written as a list of four equal lanes, and each was inserted alone: 13
 * instructions for movd and pshufd, in the loop of Stockfish's SSE4.1 networks.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: _Z5equali: pshufd\s+\$0,
 * NO-MATCH: _Z5equali: movss|unpcklps|shufps|pshufd\s+\$(198|39)
 * MATCH: _Z6loadedPKi: pshufd\s+\$0,
 * NO-MATCH: _Z6loadedPKi: movss %|unpcklps|shufps|pshufd\s+\$(198|39)
 * NO-MATCH: _Z7unequalii: pshufd\s+\$0,
 */
#include <emmintrin.h>
typedef int Ints __attribute__((vector_size(16)));
__m128i equal(int x)
{
    return _mm_set1_epi32(x);
}
__m128i loaded(const int *x)
{
    return _mm_set1_epi32(*x);
}
/* never: one lane is another scalar */
Ints unequal(int x, int y)
{
    return Ints{x, x, y, x};
}
