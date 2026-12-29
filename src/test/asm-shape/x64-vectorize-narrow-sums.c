/* A sum kept in a short is one of int in the loop, extended where it is read behind it: C's
 * conversion back to short each round changes nothing a later round reads, and kept these loops
 * scalar (68 of simple_types_constant_folding's).
 *
 * TARGET: x86_64-linux-gnu
 * WITH: sum_of_shorts: paddd
 * WITH: scaled_words: paddd
 */
short sum_of_shorts(const short *a, int n)
{
	short s = 0;
	for (int i = 0; i < n; i++)
		s += (short)(a[i] + 10);
	return s;
}

int scaled_words(const unsigned short *a, int n)
{
	unsigned short s = 0;
	for (int i = 0; i < n; i++)
		s += (unsigned short)(a[i] * 120);
	return s == 7;
}
