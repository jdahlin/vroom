/* A loaded scalar that only a broadcast reads is the broadcast's memory
 * operand: vpbroadcastd (mem), not a load, vmovd and a register broadcast.
 *
 * Why: Stockfish's NNUE propagate broadcasts one 32-bit input per step; vcc
 * wrote "movl (%rbx,%rdx,4), %edx; vmovd %edx, %xmm3; vpbroadcastd %xmm3,
 * %ymm3" (clang: vpbroadcastd (%rbx,%rdx,4), %ymm3).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mavx2
 * MATCH: splat32: vpbroadcastd\s+\d*\(%\w+(,%\w+,4)?\), %ymm
 * NO-MATCH: splat32: vmovd
 * MATCH: splat16: vpbroadcastw\s+\d*\(%\w+(,%\w+,2)?\), %ymm
 * NO-MATCH: splat16: vmovd
 */
#include <immintrin.h>

__m256i splat32(const int *p, long i)
{
	return _mm256_set1_epi32(p[i]);
}

__m256i splat16(const short *p, long i)
{
	return _mm256_set1_epi16(p[i]);
}
