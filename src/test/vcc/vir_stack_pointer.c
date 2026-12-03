/* VLAs and alloca through VIR (alloca, stacksave, stackrestore): a VLA in a loop
   frees each iteration's, alloca outlives its block, calls with stack arguments
   below an alloca, and a VLA block entered again after an alloca made in the
   loop (its exit cleared the saved sp: the alloca is not freed). */
#include <stdio.h>
#include <string.h>

__attribute__((noinline)) static long many(long a, long b, long c, long d,
					   long e, long f, long g, long h,
					   long i, long j)
{
	return a + b + c + d + e + f + g + h + i * 3 + j * 5;
}

__attribute__((noinline)) static long vla_loop(int n)
{
	char *first = 0, *last = 0;
	long sum = 0;

	for (int k = 0; k < 1000; k++) {
		int v[n + (k & 7)];

		for (int i = 0; i < n + (k & 7); i++)
			v[i] = i * k;
		sum += v[n - 1] + many(k, 1, 2, 3, 4, 5, 6, 7, 8, v[0]);
		if (!first)
			first = (char *)v;
		last = (char *)v;
	}
	/* (freed each iteration: the last one is near the first) */
	return sum + (first - last > 256 || last - first > 256);
}

__attribute__((noinline)) static long alloca_scope(int n)
{
	char *p[4];
	long s = 0;

	for (int k = 0; k < 4; k++) {
		{
			char w[n];
			memset(w, k, sizeof w);
			s += w[n - 1];
		}
		p[k] = __builtin_alloca(n + k);
		memset(p[k], 'a' + k, n + k);
	}
	for (int k = 0; k < 4; k++)
		s += p[k][n + k - 1] + many(1, 2, 3, 4, 5, 6, 7, 8, 9, k);
	return s;
}

/* an over-aligned local beside a VLA: sp realigned, the frame based on x28 */
__attribute__((noinline)) static long overaligned_vla(int n)
{
	_Alignas(64) char a[64];
	int v[n];
	long s = (long)((unsigned long)a & 63);

	for (int i = 0; i < n; i++)
		v[i] = i;
	memset(a, 3, sizeof a);
	for (int i = 0; i < n; i++)
		s += v[i] + a[i & 63] + many(1, 2, 3, 4, 5, 6, 7, 8, 9, i);
	return s;
}

int main(void)
{
	printf("%ld\n", overaligned_vla(40));
	printf("%ld\n", vla_loop(5));
	printf("%ld\n", alloca_scope(33));
	return 0;
}
