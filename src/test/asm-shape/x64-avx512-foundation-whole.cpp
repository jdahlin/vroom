/* A builtin that is one instruction on a zmm register is that instruction with AVX-512F
 * alone too.
 *
 * Why: without AVX512BW the C++ front end split each into four 16-byte parts, and there is
 * no rcp14ps on an xmm register without VEX: the assembler refused libjxl's code.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mavx512f
 * MATCH: _Z10reciprocalDv16_f: vrcp14ps\s+%zmm
 * MATCH: _Z4rootDv16_f: vrsqrt14ps\s+%zmm
 * MATCH: _Z7roundedDv16_f: vrndscaleps\s+\$1, %zmm
 * NO-MATCH: _Z10reciprocalDv16_f: %xmm
 */
#include <immintrin.h>

__m512 reciprocal(__m512 x)
{
	return _mm512_rcp14_ps(x);
}

__m512 root(__m512 x)
{
	return _mm512_rsqrt14_ps(x);
}

__m512 rounded(__m512 x)
{
	return _mm512_roundscale_ps(x, 1);
}
