/* Loops done 128, 256 and 512 bits a time, with what is left over behind them, give what a loop of one
   element a time gives: every operation, counts around each width, and a destination in front of,
   behind or on top of a source. */
/* vcc-flags: -mprefer-vector-width=512 -fno-math-errno */
#include <stdio.h>
#include <string.h>

#define NEW __attribute__((noinline))
#define COUNT 200

/* F(name, type, statement): d, a, b, c, n and i are the statement's; R also has s, the result */
#define LOOPS(F, R) \
	F(add_int, 0, int, d[i] = a[i] + b[i]) \
	F(sub_int, 0, int, d[i] = a[i] - c) \
	F(mul_int, 0, int, d[i] = a[i] * b[i] + c) \
	F(bits_int, 0, int, d[i] = (a[i] & b[i]) | (a[i] ^ c)) \
	F(shift_int, 0, int, d[i] = (a[i] >> 3) + (int)((unsigned)b[i] << 5)) \
	F(shift_uint, 1, unsigned, d[i] = (a[i] >> 7) ^ (b[i] << 9)) \
	F(less_int, 0, int, d[i] = a[i] < b[i] ? a[i] : c) \
	F(least_int, 0, int, d[i] = a[i] <= b[i] ? c : b[i]) \
	F(greater_int, 0, int, d[i] = a[i] > b[i] ? a[i] : c) \
	F(most_int, 0, int, d[i] = a[i] >= b[i] ? c : a[i]) \
	F(equal_int, 0, int, d[i] = a[i] == b[i] ? 1 : c) \
	F(unequal_int, 0, int, d[i] = a[i] != b[i] ? a[i] : c) \
	F(below_uint, 1, unsigned, d[i] = a[i] < b[i] ? 3 : c) \
	F(above_uint, 1, unsigned, d[i] = a[i] > b[i] ? a[i] : c) \
	F(under_uint, 1, unsigned, d[i] = a[i] <= b[i] ? 3 : c) \
	F(over_uint, 1, unsigned, d[i] = a[i] >= b[i] ? a[i] : c) \
	F(step_int, 0, int, d[i] = a[i] + (int)i * 3) \
	F(backward_int, 0, int, d[n - 1 - i] = a[n - 1 - i] + c) \
	F(turned_int, 0, int, d[i] = a[n - 1 - i]) \
	F(add_long, 2, long, d[i] = a[i] + b[i]) \
	F(bits_long, 2, long, d[i] = (a[i] | c) & ~b[i]) \
	F(shift_long, 2, long, d[i] = (long)((unsigned long)a[i] >> 11) - (long)((unsigned long)b[i] << 4)) \
	F(sign_long, 2, long, d[i] = (a[i] >> 13) + (b[i] >> 63) + (a[i] >> 1)) \
	F(least_long, 2, long, d[i] = a[i] <= b[i] ? c : b[i]) \
	F(greater_long, 2, long, d[i] = a[i] > b[i] ? a[i] : c) \
	F(most_long, 2, long, d[i] = a[i] >= b[i] ? c : a[i]) \
	F(unequal_long, 2, long, d[i] = a[i] != b[i] ? a[i] : c) \
	F(above_ulong, 3, unsigned long, d[i] = a[i] > b[i] ? a[i] : c) \
	F(under_ulong, 3, unsigned long, d[i] = a[i] <= b[i] ? 3 : c) \
	F(over_ulong, 3, unsigned long, d[i] = a[i] >= b[i] ? a[i] : c) \
	F(top_ulong, 3, unsigned long, d[i] = (a[i] >> 63) | (b[i] << 63) | (a[i] << 32)) \
	F(less_long, 2, long, d[i] = a[i] < b[i] ? a[i] : c) \
	F(below_ulong, 3, unsigned long, d[i] = a[i] < b[i] ? a[i] : c) \
	F(equal_long, 2, long, d[i] = a[i] == b[i] ? c : a[i]) \
	F(turned_long, 2, long, d[i] = a[n - 1 - i]) \
	F(step_long, 2, long, d[i] = a[i] ^ i) \
	F(axpy_float, 4, float, d[i] = c * a[i] + b[i]) \
	F(mix_float, 4, float, d[i] = (a[i] - b[i]) / (a[i] * a[i] + 1.5f)) \
	F(less_float, 4, float, d[i] = a[i] < b[i] ? a[i] : c) \
	F(unequal_float, 4, float, d[i] = a[i] != b[i] ? a[i] : c) \
	F(notless_float, 4, float, d[i] = !(a[i] < b[i]) ? a[i] : c) \
	F(minus_float, 4, float, d[i] = -a[i] * b[i] - c) \
	F(turned_float, 4, float, d[i] = a[n - 1 - i] + 1) \
	F(root_float, 4, float, d[i] = __builtin_sqrtf(a[i] * a[i])) \
	F(axpy_double, 5, double, d[i] = c * a[i] + b[i]) \
	F(mix_double, 5, double, d[i] = (a[i] - b[i]) / (a[i] * a[i] + 1.5)) \
	F(least_double, 5, double, d[i] = a[i] <= b[i] ? a[i] : c) \
	F(equal_double, 5, double, d[i] = a[i] == b[i] ? 1 : c) \
	F(turned_double, 5, double, d[i] = a[n - 1 - i] * c) \
	F(root_double, 5, double, d[i] = __builtin_sqrt(b[i] * b[i] + 2)) \
	R(sum_int, 0, int, s += a[i]) \
	R(dot_int, 0, int, s += a[i] * b[i]) \
	R(xor_int, 0, int, s ^= a[i]) \
	R(or_uint, 1, unsigned, s |= a[i] & 0xff0ff) \
	R(and_int, 0, int, s &= a[i] | b[i]) \
	R(most_red_int, 0, int, s = a[i] > s ? a[i] : s) \
	R(least_red_int, 0, int, s = a[i] < s ? a[i] : s) \
	R(most_red_uint, 1, unsigned, s = a[i] > s ? a[i] : s) \
	R(least_red_uint, 1, unsigned, s = a[i] < s ? a[i] : s) \
	R(sum_long, 2, long, s += a[i] - b[i]) \
	R(most_red_long, 2, long, s = a[i] > s ? a[i] : s) \
	R(least_red_long, 2, long, s = a[i] < s ? a[i] : s) \
	R(most_red_ulong, 3, unsigned long, s = a[i] > s ? a[i] : s) \
	R(least_red_ulong, 3, unsigned long, s = a[i] < s ? a[i] : s) \
	R(xor_long, 2, long, s ^= a[i])

#define FUNCTION(how, step, name, type, statement, result) \
	how static type name(type *d, const type *a, const type *b, type c, long n) \
	{ \
		type s = c; \
		for (step i = 0; i < n; i++) \
			statement; \
		return result; \
	}
/* U(name, type, statement, contracted): a * b + c rounded once, as the wide loops do it with contraction on */
#define FUSED(U) \
	U(fused_float, 6, float, d[i] = __builtin_fmaf(c, a[i], b[i]), d[i] = c * a[i] + b[i]) \
	U(fused_less_float, 6, float, d[i] = __builtin_fmaf(a[i], b[i], -c), d[i] = a[i] * b[i] - c) \
	U(fused_minus_float, 6, float, d[i] = __builtin_fmaf(-a[i], b[i], c), d[i] = c - a[i] * b[i]) \
	U(fused_none_float, 6, float, d[i] = __builtin_fmaf(-a[i], b[i], -c), d[i] = -(a[i] * b[i]) - c) \
	U(fused_double, 7, double, d[i] = __builtin_fma(c, a[i], b[i]), d[i] = c * a[i] + b[i]) \
	U(fused_less_double, 7, double, d[i] = __builtin_fma(a[i], b[i], -c), d[i] = a[i] * b[i] - c) \
	U(fused_minus_double, 7, double, d[i] = __builtin_fma(-a[i], b[i], c), d[i] = c - a[i] * b[i])

#define PLAIN_F(name, kind, type, statement) FUNCTION(NEW, long, name##_16, type, statement, s)
#define ONE_F(name, kind, type, statement) FUNCTION(NEW, volatile long, name##_1, type, statement, s)
LOOPS(PLAIN_F, PLAIN_F)
LOOPS(ONE_F, ONE_F)
#ifdef __x86_64__
#define AVX2 NEW __attribute__((target("avx2,fma")))
#define AVX512 NEW __attribute__((target("avx512f,avx512bw,avx512dq,avx512vl,fma")))
#define AVX2_F(name, kind, type, statement) FUNCTION(AVX2, long, name##_32, type, statement, s)
#define AVX512_F(name, kind, type, statement) FUNCTION(AVX512, long, name##_64, type, statement, s)
LOOPS(AVX2_F, AVX2_F)
LOOPS(AVX512_F, AVX512_F)

#define ONE_U(name, kind, type, statement, contracted) ONE_F(name, kind, type, statement)
#define AVX2_U(name, kind, type, statement, contracted) AVX2_F(name, kind, type, contracted)
#define AVX512_U(name, kind, type, statement, contracted) AVX512_F(name, kind, type, contracted)
FUSED(ONE_U)
#pragma STDC FP_CONTRACT ON
FUSED(AVX2_U)
FUSED(AVX512_U)
#pragma STDC FP_CONTRACT OFF
#endif

union data {
	int i[COUNT + 80];
	long l[COUNT + 80];
	float f[COUNT + 80];
	double d[COUNT + 80];
};

static union data source, other, target, want_source, want_target;
static int failures;

static void fill(int kind)
{
	unsigned x = 12345;

	for (int i = 0; i < COUNT + 80; i++) {
		x = x * 1103515245 + 12345;
		int v = (int)(x >> 8) % 1000 - 500, u = i % 5 ? v / 3 + i : v;
		if (kind < 2)
			source.i[i] = i % 11 ? v : (int)(x | 0x80000000u), other.i[i] = u;
		else if (kind < 4)
			source.l[i] = i % 11 ? v : (long)x << 32, other.l[i] = u;
		else if (kind == 4 || kind == 6)
			source.f[i] = (float)v / 8, other.f[i] = (float)u / 8;
		else
			source.d[i] = v / 8., other.d[i] = u / 8.;
	}
	/* (a comparison that has no order; the sign of a fused operation's NaN is nobody's promise) */
	if (kind == 4)
		source.f[9] = source.f[37] = __builtin_nanf("");
	if (kind == 5)
		source.d[9] = source.d[37] = __builtin_nan("");
	memset(&target, 0, sizeof target);
}

/* the loop into an array of its own, and `distance` elements behind or in front of its source */
#define CHECK(name, width, kind, type) \
	for (long n = 0; n <= COUNT; n += n < 70 ? 1 : 13) { \
		static const int distances[] = { 0, 1, 3, 4, 8, 15, 16, 31, 40 }; \
		for (int k = -1; k < (int)(sizeof distances / sizeof *distances); k++) { \
			for (int behind = 0; behind < 2; behind++) { \
				int distance = k < 0 ? 0 : distances[k]; \
				type *base = (type *)&source, *to = base, *from = base; \
				if (k < 0) \
					to = (type *)&target + behind; \
				else if (behind) \
					to += distance; \
				else \
					from += distance; \
				fill(kind); \
				type want = name##_1(to, from, (type *)&other, (type)5, n); \
				want_source = source, want_target = target; \
				fill(kind); \
				type got = name##_##width(to, from, (type *)&other, (type)5, n); \
				if (memcmp(&got, &want, sizeof got) || memcmp(&source, &want_source, sizeof source) || \
				    memcmp(&target, &want_target, sizeof target)) { \
					if (failures++ < 20) \
						printf("%s %d bits: %ld elements, distance %d %d\n", #name, width * 8, n, k < 0 ? -1 : distance, behind); \
				} \
			} \
		} \
	}
#define CHECK_16(name, kind, type, statement) CHECK(name, 16, kind, type)
#define CHECK_32(name, kind, type, statement) CHECK(name, 32, kind, type)
#define CHECK_64(name, kind, type, statement) CHECK(name, 64, kind, type)
#define CHECK_32_U(name, kind, type, statement, contracted) CHECK(name, 32, kind, type)
#define CHECK_64_U(name, kind, type, statement, contracted) CHECK(name, 64, kind, type)

NEW static void plain(void)
{
	LOOPS(CHECK_16, CHECK_16)
}

#ifdef __x86_64__
NEW static void avx2(void)
{
	LOOPS(CHECK_32, CHECK_32)
	FUSED(CHECK_32_U)
}

NEW static void avx512(void)
{
	LOOPS(CHECK_64, CHECK_64)
	FUSED(CHECK_64_U)
}
#endif

int main(void)
{
	plain();
#ifdef __x86_64__
	if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma"))
		avx2();
	if (__builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512dq") && __builtin_cpu_supports("avx512vl"))
		avx512();
#endif
	printf("%d differences\n", failures);
	return 0;
}
