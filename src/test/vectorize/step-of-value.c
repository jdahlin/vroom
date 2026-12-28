/*
 * A step that is a value is taken as 1, behind a test in front of the loop; not one that counts the
 * rounds of a loop around it, which is 1 in one round at most.
 *
 * Why: the test and the vector loop it guards cost Shootout/sieve, whose step is each prime in turn,
 * a third of its time.
 *
 * VECTOR: clear_by
 * SCALAR: sieve
 */
void clear_by(char *flags, long from, long to, long step)
{
	for (long k = from; k <= to; k += step)
		flags[k] = 0;
}

int sieve(char *flags, long n)
{
	int count = 0;
	for (long i = 2; i <= n; i++) {
		if (flags[i]) {
			for (long k = i + i; k <= n; k += i)
				flags[k] = 0;
			count++;
		}
	}
	return count;
}
