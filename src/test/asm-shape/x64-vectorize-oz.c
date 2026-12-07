/* -Oz runs no loop vectorizer, as clang (whose driver passes -vectorize-loops at -O2 and -Os but
 * not at -Oz); -Os and an explicit -fvectorize do (x64-vectorize-os.c).  The loop is one the
 * vectorizer takes at -O2: four int lanes, paddd.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -Oz
 * WITHOUT: add_arrays: paddd
 * WITH: add_arrays_forced: paddd
 */
void add_arrays(int *restrict a, const int *restrict b, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		a[i] += b[i];
}

__attribute__((optimize("vectorize"))) void add_arrays_forced(int *restrict a, const int *restrict b, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		a[i] += b[i];
}
