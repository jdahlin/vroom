/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* The saturating subtraction's lanes, at the boundaries and for a w that no
 * 16-bit entry reaches (the vectorizer's guard). */
#include <stdio.h>

__attribute__((noinline)) static void slide(unsigned short *h, unsigned n,
					    unsigned w)
{
	for (unsigned i = 0; i < n; i++) {
		unsigned m = h[i];
		h[i] = (unsigned short)(m >= w ? m - w : 0);
	}
}

int main(void)
{
	static const unsigned ws[] = { 0, 1, 32767, 32768, 65535, 65536, 65537,
				       0xffffffffu };
	static const unsigned short in[] = { 0, 1, 2, 32766, 32767, 32768,
					     32769, 65534, 65535 };
	unsigned short h[37];

	for (unsigned k = 0; k < sizeof ws / sizeof *ws; k++) {
		unsigned long sum = 0;

		for (unsigned i = 0; i < 37; i++)
			h[i] = in[i % 9];
		slide(h, 37, ws[k]);
		for (unsigned i = 0; i < 37; i++)
			sum = sum * 31 + h[i];
		printf("%u %lu\n", ws[k], sum);
	}
	return 0;
}
