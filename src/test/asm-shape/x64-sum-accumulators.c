/* A sum of ints with no -mtune: the vector loop has two vectors a round, each added to a register
 * of its own, and no third one, which only a measured CPU asks for (arch/x64/tuning.h).
 *
 * Why: see x64-sum-accumulators-znver5.c.  Two cost the loop nothing: it held two rounds already.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: sum: \tpaddd\t%xmm\d+, %xmm0\n(?:(?!\tj)[^\n]*\n)*\tpaddd\t%xmm\d+, %xmm1\n
 * NO-MATCH: sum: %xmm3
 */
int sum(const int *a, long n)
{
	int s = 0;

	for (long i = 0; i < n; i++)
		s += a[i];
	return s;
}
