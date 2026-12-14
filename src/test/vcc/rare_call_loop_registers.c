/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* Values live round a loop whose call runs only on some rounds stay in registers and are
   spilled around the call (vir/register-allocation.cpp, alloc_runs_every_round): more values
   than callee-saved registers, integers and doubles, a call that clobbers all it may, taken
   often, rarely and from two places. */
#include <stdio.h>

static volatile long sink;

__attribute__((noinline)) static void clobber(void)
{
	long a = sink, b = a + 1, c = b * 3, d = c ^ a, e = d + b, f = e * c, g = f - d, h = g + e;
	double x = (double)h, y = x * 1.5, z = y + x, w = z * y;
	sink = a + b + c + d + e + f + g + h + (long)(x + y + z + w) % 7;
}

__attribute__((noinline)) static long run(const unsigned char *p, long n, long a, long b, long c,
					  long d, long e, long mask, double k)
{
	long s = 0, t = 1, u = 2, v = 3, w = 4;
	double x = 0.5, y = 1.25;

	for (long i = 0; i < n; i++) {
		if ((i & mask) == 0)
			clobber();
		s += p[i & 63] + a;
		t ^= s + b;
		u += t * c + d + e;
		v += u >> 3;
		w ^= v + s;
		x += k * (double)(s & 15);
		y += x * 0.001;
		if (w % 101 == 0)
			clobber();
	}
	return s + t + u + v + w + (long)x + (long)y;
}

int main(void)
{
	unsigned char p[64];

	for (int i = 0; i < 64; i++)
		p[i] = (unsigned char)(i * 37 + 11);
	for (long mask = 0; mask <= 1023; mask = mask * 4 + 3)
		printf("%ld\n", run(p, 5000, 1, 2, 3, 4, 5, mask, 0.25));
	return 0;
}
