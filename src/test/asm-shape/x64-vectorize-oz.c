/* -Oz runs no loop vectorizer, as clang (whose driver passes -vectorize-loops at -O2 and -Os but
 * not at -Oz); -Os (x64-vectorize-os.c) and -Oz -fvectorize (x64-vectorize-oz-forced.c) do.  The
 * loop is one the vectorizer takes at -O2: four int lanes, paddd.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -Oz
 * WITHOUT: add_arrays: paddd
 */
void add_arrays(int *restrict a, const int *restrict b, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		a[i] += b[i];
}
