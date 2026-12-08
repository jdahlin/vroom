/* -Oz leaves the loop vectorizer off only by default: an explicit -fvectorize turns it on, as
 * clang's -Oz -fvectorize (x64-vectorize-oz.c).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -Oz -fvectorize
 * WITH: add_arrays: paddd
 */
void add_arrays(int *restrict a, const int *restrict b, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		a[i] += b[i];
}
