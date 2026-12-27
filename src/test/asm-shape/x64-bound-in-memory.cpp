/* A loop over 8-byte elements whose bound is an int read from an object: the lanes have the
 * elements' width.
 *
 * Why: the first load of the loop gave the width, here the bound's, so the sum of a member array
 * of 64-bit numbers stayed scalar: 1.02 cycles an element, 0.29 on lanes.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: sum: \tpaddq\t
 */
struct Numbers {
	const unsigned long *w;
	int n;
};

extern "C" unsigned long sum(const Numbers &x)
{
	unsigned long s = 0;

	for (int i = 0; i < x.n; i++)
		s += x.w[i];
	return s;
}
