/* A sum of ints for Zen 5: the vector loop adds four vectors a round, each to a register of its
 * own, and adds the four registers together behind the loop.
 *
 * Why: an addition waits for the last one to the same register, two cycles on Zen 5, which can
 * start four in one cycle.  Summing 2048 ints took 0.50 cycles an int in one register and 0.17 in
 * four.  The number of registers is the CPU's (arch/x64/tuning.h): x64-sum-accumulators.c is
 * the same loop for a CPU nobody measured.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mtune=znver5
 * MATCH: sum: \tpaddd\t%xmm\d+, %xmm0\n(?:(?!\tj)[^\n]*\n)*\tpaddd\t%xmm\d+, %xmm1\n(?:(?!\tj)[^\n]*\n)*\tpaddd\t%xmm\d+, %xmm2\n(?:(?!\tj)[^\n]*\n)*\tpaddd\t%xmm\d+, %xmm3\n
 */
int sum(const int *a, long n)
{
	int s = 0;

	for (long i = 0; i < n; i++)
		s += a[i];
	return s;
}
