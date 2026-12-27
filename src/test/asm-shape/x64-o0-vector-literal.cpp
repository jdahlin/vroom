/* At -O0 a vector literal is built whole: one 32-byte store for a zero
 * vector, lanes inserted in a register for a 16-byte one, never lane stores
 * that the load of the vector cannot be forwarded from.
 *
 * Why: Stockfish's AVX2 NNUE code at -O0 spent a third of find_nnz in a
 * store-forwarding stall: _mm256_setzero_si256() was two 16-byte stores
 * overwritten by four movq $0, read back by one 32-byte load, and
 * _mm_loadl_epi64 two 8-byte stores read by a 16-byte load (clang: vxorps,
 * vmovq).  vcc ran 14% more cycles than clang++ with fewer instructions.
 *
 * A 256-bit set intrinsic (set1 and set: eight 4-byte lane stores in memory,
 * read back by one 32-byte load) is built in registers by x86-vector-elements,
 * which now also runs below -O2.  Stockfish's propagate and dpbusd spent a
 * third of their cycles on that load.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -mavx2
 * NO-MATCH: zero256: movq\s+\$0
 * MATCH: zero256: vmovups\s+%ymm\d+, -?\d+\(%r12\)
 * NO-MATCH: low64: movq\s+\$0
 * MATCH: low64: vmovq\s+%\w+, %xmm
 * MATCH: copy32: vzeroupper
 * MATCH: splat32: vpbroadcastd|vpblendd
 * NO-MATCH: splat32: vmovups\s+-\d+\(%r12\), %ymm
 * MATCH: splat16: vpbroadcast[wdq]|vpblendd
 * NO-MATCH: splat16: vmovups\s+-\d+\(%r12\), %ymm
 */
#include <immintrin.h>
typedef long long v4di __attribute__((vector_size(32)));
typedef long long v2di __attribute__((vector_size(16)));

extern "C" v4di zero256(v4di a, v4di *out)
{
	v4di z = (v4di){0, 0, 0, 0};
	*out = z;
	return a;
}

extern "C" v2di low64(const long long *p)
{
	return (v2di){*p, 0};
}

extern "C" __m256i splat32(int a)
{
	return _mm256_set1_epi32(a);
}

extern "C" __m256i splat16(void)
{
	return _mm256_set1_epi16(1);
}

/* a function whose only wide use is a 32-byte block copy (ymm moves) still
 * clears the upper halves before it calls legacy SSE code */
struct Block { long long w[4]; };
extern "C" void use(Block *);
extern "C" void copy32(Block *to, const Block *from)
{
	*to = *from;
	use(to);
}
