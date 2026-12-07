/* The vectorized "m >= w ? m - w : 0" of 16-bit entries is one psubusw.
 *
 * Why: zlib's slide_hash (in fill_window) ran 20.9M instructions at level 1
 * to clang's 5.7M, comparing, negating and masking each vector.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -O3
 * WITH: slide: psubusw
 * WITHOUT: slide: pcmpgtw
 */
void slide(unsigned short *h, unsigned n, unsigned w)
{
	for (unsigned i = 0; i < n; i++) {
		unsigned m = h[i];
		h[i] = (unsigned short)(m >= w ? m - w : 0);
	}
}
