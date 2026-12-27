/* The larger of two ints on lanes is pmaxsd with SSE4.1, the smaller of two unsigned ones pminud.
 *
 * Why: x86-operators (arch/x64/vir/operators.cpp) knew only comparisons written as intrinsics, so
 * the vectorizer's stayed a compare and three operations: 0.84 cycles an element, 0.17 with pmaxsd.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -msse4.1
 * MATCH: largest: \tpmaxsd\t
 * NO-MATCH: largest: \tpcmpgtd
 * MATCH: smallest: \tpminud\t
 */
int largest(const int *a, long n)
{
	int s = a[0];

	for (long i = 0; i < n; i++)
		s = s < a[i] ? a[i] : s;
	return s;
}

unsigned smallest(const unsigned *a, long n)
{
	unsigned s = a[0];

	for (long i = 0; i < n; i++)
		s = a[i] < s ? a[i] : s;
	return s;
}
