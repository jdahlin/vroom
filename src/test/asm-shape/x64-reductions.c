/* Reductions on lanes: the largest of an array, its bits joined, 64-bit sums of ints, and bytes added
 * and compared (vir/pass/vectorize.cpp).
 *
 * Why: these loops ran one element at a time, 2 to 23 times slower than on lanes (cycles an element
 * on Zen 5: largest 5.02 -> 0.84, or 1.02 -> 0.24, bytes apart 2.02 -> 0.09), and so than clang's.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: largest: \tpcmpgtd
 * NO-MATCH: largest: \tpextrd|\tpshufd[^\n]*\n[^\n]*\n\tcmpl
 * MATCH: joined: \tpor\t
 * MATCH: wide: \tpaddq\t
 * MATCH: bytes: \tpsadbw\t
 * MATCH: apart: \tpsadbw\t
 * MATCH: apart_abs: \tpsadbw\t
 * NO-MATCH: apart_abs: abs@PLT
 */
int largest(const int *a, long n)
{
	int s = a[0];

	for (long i = 0; i < n; i++)
		s = s < a[i] ? a[i] : s;
	return s;
}

unsigned joined(const unsigned *a, long n)
{
	unsigned s = 0;

	for (long i = 0; i < n; i++)
		s |= a[i];
	return s;
}

long wide(const int *a, long n)
{
	long s = 0;

	for (long i = 0; i < n; i++)
		s += a[i];
	return s;
}

unsigned bytes(const unsigned char *a, long n)
{
	unsigned s = 0;

	for (long i = 0; i < n; i++)
		s += a[i];
	return s;
}

int apart(const unsigned char *a, const unsigned char *b, long n)
{
	int s = 0;

	for (long i = 0; i < n; i++) {
		int d = a[i] - b[i];

		s += d < 0 ? -d : d;
	}
	return s;
}

int apart_abs(const unsigned char *a, const unsigned char *b, long n)
{
	int s = 0;

	for (long i = 0; i < n; i++)
		s += __builtin_abs(a[i] - b[i]);
	return s;
}
