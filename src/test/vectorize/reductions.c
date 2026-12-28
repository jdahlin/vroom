/*
 * Reductions of integers: a sum, xor, or, and; with several terms a round, one of them the counter.
 *
 * Why: `r = r ^ (i + 1) ^ a[i]` of llvm-test-suite's BenchmarkGame/puzzle ran at 3.8 times clang's
 * cycles: only a sum of one term was vectorized.
 *
 * VECTOR: xor_terms
 * VECTOR: or_all
 * VECTOR: and_all
 * VECTOR: two_sums
 * VECTOR: less_and_more
 * SCALAR: taken_from
 * SCALAR: mixed
 * SCALAR: read_between
 */
int xor_terms(const int *a, int n)
{
	int r = 0;
	for (int i = 0; i < n; i++)
		r = r ^ (i + 1) ^ a[i];
	return r;
}

long or_all(const long *a, int n)
{
	long r = 0;
	for (int i = 0; i < n; i++)
		r |= a[i];
	return r;
}

int and_all(const int *a, int r, int n)
{
	for (int i = 0; i < n; i++)
		r &= a[i];
	return r;
}

int two_sums(const int *a, const int *b, int n)
{
	int s = 0;
	for (int i = 0; i < n; i++) {
		s += a[i];
		s += b[i];
	}
	return s;
}

unsigned less_and_more(const unsigned *a, const unsigned *b, unsigned s, int n)
{
	for (int i = 0; i < n; i++)
		s = s - a[i] + b[i];
	return s;
}

/* a[i] - s changes the sign of s in each round */
unsigned taken_from(const unsigned *a, unsigned s, int n)
{
	for (int i = 0; i < n; i++)
		s = a[i] - s;
	return s;
}

/* two operations are no one reduction */
unsigned mixed(const unsigned *a, const unsigned *b, unsigned s, int n)
{
	for (int i = 0; i < n; i++)
		s = (s ^ a[i]) + b[i];
	return s;
}

/* the value between the two terms is stored */
void read_between(const int *a, int *restrict b, int n, int s)
{
	for (int i = 0; i < n; i++) {
		s += a[i];
		b[i] = s;
		s += i;
	}
}
