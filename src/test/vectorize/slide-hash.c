/*
 * zlib's slide_hash (deflate.c): clang vectorizes it with a saturating
 * subtraction.  Three shapes, from the easiest to zlib's own.
 *
 * VECTOR: up_for
 * VECTOR: down_for
 * VECTOR: down_do
 */
typedef unsigned short u16;

void up_for(u16 *h, unsigned n, unsigned w)
{
	for (unsigned i = 0; i < n; i++) {
		unsigned m = h[i];
		h[i] = (u16)(m >= w ? m - w : 0);
	}
}

void down_for(u16 *h, unsigned n, unsigned w)
{
	for (int i = n - 1; i >= 0; i--) {
		unsigned m = h[i];
		h[i] = (u16)(m >= w ? m - w : 0);
	}
}

void down_do(u16 *h, unsigned n, unsigned w)
{
	u16 *p = &h[n];
	do {
		unsigned m = *--p;
		*p = (u16)(m >= w ? m - w : 0);
	} while (--n);
}
