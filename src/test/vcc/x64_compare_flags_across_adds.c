/* A branch on a compare reads the compare's flags across the additions between them only when
 * those leave the flags: a pointer addition is an lea, an integer addition or subtraction is
 * not, unless the lowering keeps the flags somewhere else.  The compare is of two bytes
 * (the second load is its memory operand) and its result is used after the sums.  Equal and
 * unequal bytes, and sums that are zero, negative and carry, so a branch that read the flags of
 * the sum instead would go the wrong way.  Output is compared with clang's. */
#include <stdio.h>

#define NOINLINE __attribute__((noinline))

static NOINLINE long chain_ptr(const unsigned char *s, const unsigned char *m, long n)
{
	int eq = *s == *m;

	s += n;
	m += n;
	if (eq)
		return (long)s - (long)m + 1;
	return (long)m - (long)s + 2;
}

static NOINLINE long chain_int(const unsigned char *s, const unsigned char *m, long n, long k)
{
	int eq = *s == *m;
	long a = n + k, b = n - k;

	if (eq)
		return a * 3 + b;
	return a - b * 5;
}

static NOINLINE long chain_both(const unsigned char *s, const unsigned char *m, long n, long k)
{
	int eq = *s == *m;
	const unsigned char *s2 = s + n;
	long a = n - k;
	const unsigned char *m2 = m + k;
	long b = k + 1;

	if (eq)
		return ((long)s2 - (long)s) + a * b + ((long)m2 - (long)m);
	return ((long)s2 - (long)m2) - a - b;
}

static NOINLINE long chain_word(const unsigned *s, const unsigned *m, long n)
{
	int ne = *s != *m;
	long a = n + n;

	if (ne)
		return a;
	return a - 1;
}

int main(void)
{
	/* one object, with room on both sides for every offset tested (-1 .. 1000 past d's bytes) */
	static unsigned char buf[16 + 8 + 1024];
	unsigned char *d = buf + 16;
	const unsigned char init[8] = {7, 9, 7, 200, 7, 8, 9, 200};

	for (int i = 0; i < 8; i++)
		d[i] = init[i];
	const unsigned char *x = d, *y = d + 4;
	unsigned w1[2] = {5, 6}, w2[2] = {5, 7};
	long ns[] = {0, 1, -1, 3, 1000};
	int fail = 0;

	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++)
			for (unsigned a = 0; a < sizeof ns / sizeof ns[0]; a++)
				for (unsigned b = 0; b < sizeof ns / sizeof ns[0]; b++) {
					const unsigned char *s = x + i, *m = y + j;
					long n = ns[a], k = ns[b];

					printf("%ld %ld %ld %ld\n", chain_ptr(s, m, n), chain_int(s, m, n, k),
					       chain_both(s, m, n, k), chain_word(w1 + (i & 1), w2 + (j & 1), n));
				}
	return fail;
}
