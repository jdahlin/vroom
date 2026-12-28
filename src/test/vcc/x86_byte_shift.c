/* every count of _mm_slli_si128 and _mm_srli_si128, the bytes checked */
#if defined __x86_64__
#include <emmintrin.h>

static int check(__m128i v, int from)
{
	unsigned char b[16];
	_mm_storeu_si128((__m128i *)b, v);
	for (int i = 0; i < 16; i++) {
		int at = i + from, want = 0;
		if (at >= 0 && at < 16)
			want = at + 1;
		if (b[i] != want)
			return 1;
	}
	return 0;
}

#define COUNT(n) bad += check(_mm_slli_si128(x, n), -(n)) + check(_mm_srli_si128(x, n), n);

int main(void)
{
	unsigned char b[16];
	int bad = 0;
	for (int i = 0; i < 16; i++)
		b[i] = (unsigned char)(i + 1);
	volatile __m128i kept = _mm_loadu_si128((const __m128i *)b);
	__m128i x = kept;
	COUNT(0) COUNT(1) COUNT(2) COUNT(3) COUNT(4) COUNT(5) COUNT(6) COUNT(7) COUNT(8)
	COUNT(9) COUNT(10) COUNT(11) COUNT(12) COUNT(13) COUNT(14) COUNT(15) COUNT(16) COUNT(40)
	return bad;
}
#else
int main(void)
{
	return 0;
}
#endif
