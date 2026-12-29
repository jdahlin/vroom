/* A loop over 2-byte integers that computes in 32 bits runs four elements at a time: a sum of the
 * products of pairs is one pmaddwd, and a sum kept within a sample's range is packssdw's.
 *
 * Why: it is what a mixer, a filter or a neural network of 16-bit weights does (PAQ8p spends half its
 * time here, twice clang's while it was scalar).  Lanes of 16 bits cannot hold the products.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: dot: pmaddwd
 * WITHOUT: dot: pslld|pmuludq
 * WITH: products: pmaddwd
 * WITHOUT: products: pmuludq
 * WITH: mix: packssdw
 * WITHOUT: mix: pslld|pcmpgtd
 * WITHOUT: evens: pmaddwd|movups|movdqu
 */
int dot(const short *t, const short *w, int n)
{
	int sum = 0;
	for (int i = 0; i < n; i += 2)
		sum += (t[i] * w[i] + t[i + 1] * w[i + 1]) >> 8;
	return sum;
}

int products(const short *t, const short *w, int n)
{
	int sum = 0;
	for (int i = 0; i < n; i++)
		sum += t[i] * w[i];
	return sum;
}

void mix(short *restrict to, const short *from, int n, int volume)
{
	for (int i = 0; i < n; i++) {
		int x = to[i] + (from[i] * volume >> 15);
		if (x < -32768)
			x = -32768;
		if (x > 32767)
			x = 32767;
		to[i] = x;
	}
}

/* (a vector of pairs would read the element behind the last) */
int evens(const short *t, int n)
{
	int sum = 0;
	for (int i = 0; i < n; i += 2)
		sum += t[i];
	return sum;
}
