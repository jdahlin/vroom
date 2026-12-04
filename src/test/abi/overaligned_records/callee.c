#include "ov.h"
long long aligned_ok(const void *p, unsigned al)
{
	return ((unsigned long)p & (al - 1)) == 0;
}
long long take32(int k, struct a32 x, long long tail)
{
	return k + x.v[0] * 3 + x.v[1] * 5 + x.v[2] * 7 + tail +
	       1000 * aligned_ok(&x, 32);
}
long long take64(struct a64 x, int k)
{
	long long s = k;
	for (int i = 0; i < 5; i++)
		s = s * 11 + x.v[i];
	return s + 1000000 * aligned_ok(&x, 64);
}
long long many(long a, long b, long c, long d, long e, long f, long g,
               long h, struct a64 x, struct a32 y, t64 z, long i)
{
	return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h +
	       x.v[4] * 9 + y.v[2] * 10 + z.c * 11 + (long)z.d * 12 + i * 13 +
	       100000 * (aligned_ok(&x, 64) + aligned_ok(&y, 32) +
	                 aligned_ok(&z, 64));
}
struct a64 make64(long long seed)
{
	struct a64 r;
	for (int i = 0; i < 5; i++)
		r.v[i] = seed * (i + 1);
	return r;
}
t64 maket(char c, double d)
{
	t64 r = {c, d};
	return r;
}
double takeh(double a, struct h32 x, double b, double c, double d, double e,
             struct h32 y, int k)
{
	return a + x.d[0] * 2 + x.d[3] * 3 + b + c + d + e + y.d[1] * 5 +
	       y.d[3] * 7 + k + 1000 * (aligned_ok(&x, 32) + aligned_ok(&y, 32));
}
