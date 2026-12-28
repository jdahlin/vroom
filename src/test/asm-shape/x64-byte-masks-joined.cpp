/* The 64 bits of two vpmovmskb: the instruction cleared the upper half of its register, and the
 * sign of the one shifted up is shifted out, so neither is extended; `a & ~b` is andn, also where the
 * complement is an exclusive or with -1.  (simdjson's to_bitmask: two instructions for each of the
 * eight masks of a block.)
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2 -mbmi
 * WITH: joined: vpmovmskb
 * WITHOUT: joined: movslq|movl|cltq
 * WITH: cleared: andnq
 * WITHOUT: cleared: xorq
 */
#include <immintrin.h>
extern "C" {
unsigned long long joined(__m256i low, __m256i high)
{
	unsigned int first = (unsigned int)_mm256_movemask_epi8(low);
	unsigned long long second = _mm256_movemask_epi8(high);
	return first | second << 32;
}

unsigned long long cleared(unsigned long long a, unsigned long long b)
{
	return a & ~b;
}
}
