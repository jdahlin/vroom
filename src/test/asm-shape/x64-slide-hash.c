/* zlib's slide_hash (deflate.c) at -O3: `m >= wsize ? m - wsize : 0` on the unsigned 16-bit
 * entries the loop vectorizer holds in eight lanes is one saturating subtraction, psubusw
 * (clang's too), not a compare, a subtraction and two ands (vectorize.cpp clamped_sub_lanes).
 * A wsize above 65535 is clamped to 65535 first, which leaves every lane 0 as the scalar loop does.
 * Both zlib's ternary and the `m < wsize ? 0 : m - wsize` it canonicalises to.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O3
 * WITH: slide_hash: psubusw
 * WITHOUT: slide_hash: pcmpgtw
 * WITHOUT: slide_hash: psubw
 * WITHOUT: slide_hash: pandn?
 * WITH: slide_less: psubusw
 * WITHOUT: slide_less: psubw
 */
typedef unsigned short Pos;

void slide_hash(Pos *head, unsigned n, unsigned wsize)
{
	Pos *p = head + n;

	do {
		unsigned m = *--p;

		*p = (Pos)(m >= wsize ? m - wsize : 0);
	} while (--n);
}

void slide_less(Pos *h, unsigned n, unsigned w)
{
	for (unsigned i = 0; i < n; i++) {
		unsigned m = h[i];

		h[i] = (Pos)(m < w ? 0 : m - w);
	}
}
