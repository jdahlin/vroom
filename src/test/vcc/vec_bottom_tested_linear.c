/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Loops tested at their end whose stored value is linear: the vectorizer clones such a
   value for the trip count at the entry, and the body must still use the current
   one, not that snapshot (CodeRabbit on PR 1024).  Lengths around the vector width. */
#include <stdio.h>

__attribute__((noinline)) static void wide(long long *a, long long n)
{
	long long i = 0;
	do {
		++i;
		a[i] = i;
	} while (i < n);
}

__attribute__((noinline)) static void scaled(int *a, int n)
{
	int i = 0;
	do {
		++i;
		a[i] = i * 3;
	} while (i < n);
}

__attribute__((noinline)) static void next(int *a, int n)
{
	int i = 0;
	do {
		int j = i + 1;
		a[j] = j;
		i = j;
	} while (i < n);
}

int main(void)
{
	static long long a[64];
	static int b[64], c[64];

	for (int n = 1; n < 40; n++) {
		unsigned long s = 0;

		for (int i = 0; i < 64; i++)
			a[i] = b[i] = c[i] = -1;
		wide(a, n);
		scaled(b, n);
		next(c, n);
		for (int i = 0; i < 64; i++)
			s = s * 31 + (unsigned long)a[i] + 3u * (unsigned)b[i] +
			    7u * (unsigned)c[i];
		printf("%d %lx\n", n, s);
	}
	return 0;
}
