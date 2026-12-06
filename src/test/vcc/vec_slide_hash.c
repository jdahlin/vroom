/* zlib's slide_hash loop in three shapes, vectorized at -O3: every length around the
   vector width, bounds up to and past 65535, and the elements outside left alone */
#include <stdio.h>

typedef unsigned short u16;

__attribute__((noinline)) static void up_for(u16 *h, unsigned n, unsigned w)
{
	for (unsigned i = 0; i < n; i++) {
		unsigned m = h[i];
		h[i] = (u16)(m >= w ? m - w : 0);
	}
}

__attribute__((noinline)) static void down_for(u16 *h, unsigned n, unsigned w)
{
	for (int i = n - 1; i >= 0; i--) {
		unsigned m = h[i];
		h[i] = (u16)(m >= w ? m - w : 0);
	}
}

__attribute__((noinline)) static void down_do(u16 *h, unsigned n, unsigned w)
{
	u16 *p = &h[n];
	do {
		unsigned m = *--p;
		*p = (u16)(m >= w ? m - w : 0);
	} while (--n);
}

int main(void)
{
	static const unsigned bounds[] = { 0, 1, 100, 32767, 32768, 32769, 65534, 65535, 65536, 65537, 0x7fffffff, 0xffffffff };
	static void (*const shapes[])(u16 *, unsigned, unsigned) = { up_for, down_for, down_do };
	u16 h[140];
	unsigned bad = 0;

	for (unsigned s = 0; s < 3; s++)
		for (unsigned b = 0; b < sizeof bounds / sizeof *bounds; b++)
			for (unsigned n = s == 2; n <= 100; n++)
				for (unsigned off = 0; off < 3; off++) {
					for (unsigned i = 0; i < 140; i++)
						h[i] = (u16)(i * 12347 + n * 7 + (i % 5 == 0 ? 65535 : 0));
					shapes[s](h + 8 + off, n, bounds[b]);
					for (unsigned i = 0; i < 140; i++) {
						u16 was = (u16)(i * 12347 + n * 7 + (i % 5 == 0 ? 65535 : 0));
						u16 want = was;
						if (i >= 8 + off && i < 8 + off + n)
							want = (u16)(was >= bounds[b] ? was - bounds[b] : 0);
						bad += h[i] != want;
					}
				}
	printf("%u wrong\n", bad);
	return bad != 0;
}
