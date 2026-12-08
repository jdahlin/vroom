/* -Os keeps the loop vectorizer, as clang; -Oz drops it unless -fvectorize is given
 * (x64-vectorize-oz.c, x64-vectorize-oz-forced.c).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -Os
 * WITH: add_arrays: paddd
 */
void add_arrays(int *restrict a, const int *restrict b, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		a[i] += b[i];
}
