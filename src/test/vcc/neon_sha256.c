/*% requires arch=aarch64 */
/* <arm_neon.h>'s SHA-256 instructions and vrev32q_u8: one block, the digest of "abc" (FIPS 180-4) */
#include <arm_neon.h>
#include <stdio.h>
#include <string.h>

static unsigned k[64];

/* the constants: the cube roots' fractions of the first 64 primes */
static void constants(void)
{
	int n = 0;
	for (unsigned p = 2; n < 64; p++) {
		int prime = 1;
		for (unsigned d = 2; d * d <= p; d++)
			prime &= p % d != 0;
		if (!prime)
			continue;
		/* the largest r with r^3 <= p * 2^96 */
		unsigned __int128 r = 0;
		for (int bit = 35; bit >= 0; bit--) {
			unsigned __int128 t = r | (unsigned __int128)1 << bit;
			if (t * t * t <= (unsigned __int128)p << 96)
				r = t;
		}
		k[n++] = (unsigned)r;
	}
}

int main(void)
{
	unsigned char block[64] = "abc\x80";
	unsigned h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
			 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
	block[63] = 24;
	constants();
	uint32x4_t s0 = vld1q_u32(h), s1 = vld1q_u32(h + 4);
	uint32x4_t a = s0, e = s1, m[4];
	for (int i = 0; i < 4; i++)
		m[i] = vreinterpretq_u32_u8(vrev32q_u8(vld1q_u8(block + 16 * i)));
	for (int i = 0; i < 16; i++) {
		if (i >= 4)
			m[i & 3] = vsha256su1q_u32(vsha256su0q_u32(m[i & 3], m[(i + 1) & 3]),
						   m[(i + 2) & 3], m[(i + 3) & 3]);
		uint32x4_t wk = vaddq_u32(m[i & 3], vld1q_u32(&k[4 * i]));
		uint32x4_t before = s0;
		s0 = vsha256hq_u32(s0, s1, wk);
		s1 = vsha256h2q_u32(s1, before, wk);
	}
	vst1q_u32(h, vaddq_u32(s0, a));
	vst1q_u32(h + 4, vaddq_u32(s1, e));
	for (int i = 0; i < 8; i++)
		printf("%08x", h[i]);
	printf("\n");
	return 0;
}
