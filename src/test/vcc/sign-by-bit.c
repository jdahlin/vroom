/* A float negated by one bit of a number, of either width, tested set and clear, and bits of a float
   joined with others: zeros, infinities and the sign of a NaN too. */
#define NOINLINE __attribute__((noinline))

NOINLINE static double d_set(int h, double x) { return h & 1 ? -x : x; }
NOINLINE static double d_clear(int h, double x) { return h & 1 ? x : -x; }
NOINLINE static double d_high(long long h, double x) { return h & (1LL << 40) ? -x : x; }
NOINLINE static double d_top(unsigned long long h, double x) { return h & (1ULL << 63) ? -x : x; }
NOINLINE static float f_set(int h, float x) { return h & 8 ? -x : x; }
NOINLINE static float f_clear(long long h, float x) { return (h & 1 << 30) == 0 ? -x : x; }
NOINLINE static float f_top(unsigned h, float x) { return h & 1u << 31 ? -x : x; }
NOINLINE static float f_past(long long h, float x) { return h & (1LL << 32) ? -x : x; }
NOINLINE static double two(int h, double x, double y)
{
	return ((h & 1) == 0 ? x : -x) + ((h & 2) == 0 ? y : -y);
}

NOINLINE static unsigned long long d_bits(double x)
{
	unsigned long long b;
	__builtin_memcpy(&b, &x, sizeof b);
	return b;
}
NOINLINE static unsigned f_bits(float x)
{
	unsigned b;
	__builtin_memcpy(&b, &x, sizeof b);
	return b;
}
NOINLINE static float f_joined(const float *x, const unsigned *h)
{
	union {
		float f;
		unsigned u;
	} p = {*x};
	p.u ^= *h;
	return p.f;
}
NOINLINE static double d_masked(double x, unsigned long long keep, unsigned long long set)
{
	union {
		double d;
		unsigned long long u;
	} p = {x};
	p.u = (p.u & keep) | set;
	return p.d;
}

int main(void)
{
	const unsigned long long top = 1ULL << 63;
	const double d[] = {0.0, -0.0, 1.5, -2.25, __builtin_inf(), __builtin_nan("")};
	const float f[] = {0.0f, -0.0f, 1.5f, -2.25f, __builtin_inff(), __builtin_nanf("")};

	for (int i = 0; i < 6; i++) {
		const unsigned long long b = d_bits(d[i]);
		const unsigned s = f_bits(f[i]), sign = 1u << 31;

		for (int h = 0; h < 16; h++) {
			if (d_bits(d_set(h, d[i])) != (h & 1 ? b ^ top : b))
				return 1;
			if (d_bits(d_clear(h, d[i])) != (h & 1 ? b : b ^ top))
				return 2;
			if (f_bits(f_set(h, f[i])) != (h & 8 ? s ^ sign : s))
				return 3;
		}
		if (d_bits(d_high(1LL << 40 | 5, d[i])) != (b ^ top) || d_bits(d_high(~(1LL << 40), d[i])) != b)
			return 4;
		if (d_bits(d_top(top, d[i])) != (b ^ top) || d_bits(d_top(~top, d[i])) != b)
			return 5;
		if (f_bits(f_clear(0, f[i])) != (s ^ sign) || f_bits(f_clear(-1, f[i])) != s)
			return 6;
		if (f_bits(f_top(sign, f[i])) != (s ^ sign) || f_bits(f_top(~sign, f[i])) != s)
			return 7;
		if (f_bits(f_past(1LL << 32, f[i])) != (s ^ sign) || f_bits(f_past(~(1LL << 32), f[i])) != s)
			return 8;
		if (f_bits(f_joined(&f[i], &sign)) != (s ^ sign))
			return 9;
		if (d_bits(d_masked(d[i], 0xfffff, top | 3)) != ((b & 0xfffff) | top | 3))
			return 10;
	}
	for (int h = 0; h < 4; h++)
		if (two(h, 3, 5) != (h & 1 ? -3 : 3) + (h & 2 ? -5 : 5))
			return 11;
	return 0;
}
