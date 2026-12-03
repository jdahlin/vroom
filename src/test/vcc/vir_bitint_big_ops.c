/* _BitInt wider than 128 bits (x86-64 only: clang refuses them on arm64):
   *, /, %, shifts and float conversions on generated values of a few widths,
   signed and unsigned, printed as words to compare with clang. */
#include <stdio.h>
#include <string.h>

static unsigned long long seed = 0x9e3779b97f4a7c15ull;
static unsigned long long next(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return seed;
}

static unsigned long long sum;
static void mix(const void *p, unsigned size)
{
	unsigned long long w[8] = {0};
	memcpy(w, p, size);
	for (unsigned i = 0; i < (size + 7) / 8; i++)
		sum = (sum ^ w[i]) * 0x100000001b3ull + i;
}

#ifdef __x86_64__
#define OPS(T, NAME)                                                            \
	__attribute__((noinline)) static T NAME##_mul(T a, T b) { return a * b; } \
	__attribute__((noinline)) static T NAME##_div(T a, T b) { return a / b; } \
	__attribute__((noinline)) static T NAME##_rem(T a, T b) { return a % b; } \
	__attribute__((noinline)) static T NAME##_shl(T a, int n)                 \
	{                                                                         \
		return a << n;                                                    \
	}                                                                         \
	__attribute__((noinline)) static T NAME##_shr(T a, int n)                 \
	{                                                                         \
		return a >> n;                                                    \
	}                                                                         \
	__attribute__((noinline)) static double NAME##_tod(T a) { return a; }   \
	__attribute__((noinline)) static float NAME##_tof(T a) { return a; }    \
	__attribute__((noinline)) static T NAME##_fromd(double d) { return d; } \
	__attribute__((noinline)) static T NAME##_fromf(float d) { return d; }  \
	static T NAME##_make(int bits)                                            \
	{                                                                         \
		T v = 0;                                                          \
		for (int i = 0; i < 9; i++)                                       \
			v = (v << 64) | (T)next();                                \
		if (bits < 512)                                                   \
			v >>= next() % (unsigned)bits;                            \
		if (next() & 1)                                                   \
			v = -v;                                                   \
		return v;                                                         \
	}                                                                         \
	static void NAME##_run(int bits)                                          \
	{                                                                         \
		for (int k = 0; k < 200; k++) {                                   \
			T a = NAME##_make(bits), b = NAME##_make(bits);           \
			T r = NAME##_mul(a, b);                                   \
			mix(&r, sizeof r);                                        \
			if (b != 0 && !(b == -1 && a == ~(T)0 << (bits - 1))) {   \
				r = NAME##_div(a, b);                             \
				mix(&r, sizeof r);                                \
				r = NAME##_rem(a, b);                             \
				mix(&r, sizeof r);                                \
			}                                                         \
			int n = (int)(next() % (unsigned)bits);                   \
			r = NAME##_shl(a, n);                                     \
			mix(&r, sizeof r);                                        \
			r = NAME##_shr(a, n);                                     \
			mix(&r, sizeof r);                                        \
			double d = NAME##_tod(a);                                 \
			mix(&d, sizeof d);                                        \
			float f = NAME##_tof(a);                                  \
			mix(&f, sizeof f);                                        \
			d = (double)(long long)next() * 0x1p40;                   \
			if ((T)-1 > 0 && d < 0)                                   \
				d = -d;                                           \
			r = NAME##_fromd(d);                                      \
			mix(&r, sizeof r);                                        \
			r = NAME##_fromd(d * 1e-30);                              \
			mix(&r, sizeof r);                                        \
			r = NAME##_fromf((float)d);                               \
			mix(&r, sizeof r);                                        \
		}                                                                 \
		printf("%d %llx\n", bits, sum);                                   \
	}

OPS(_BitInt(129), s129)
OPS(unsigned _BitInt(129), u129)
OPS(_BitInt(200), s200)
OPS(unsigned _BitInt(256), u256)
OPS(_BitInt(256), s256)
OPS(_BitInt(511), s511)
OPS(unsigned _BitInt(512), u512)
#endif

int main(void)
{
#ifdef __x86_64__
	s129_run(129);
	u129_run(129);
	s200_run(200);
	u256_run(256);
	s256_run(256);
	s511_run(511);
	u512_run(512);
#endif
	puts("done");
	return 0;
}
