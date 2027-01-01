/* flags: -std=gnu23 */
/* clang's type-generic functions of a vector's lanes: each lane is what the scalar function gives, and the reductions of floating-point lanes */
typedef float F4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
typedef double D4 __attribute__((vector_size(32)));
typedef int I4 __attribute__((vector_size(16)));
typedef long long L2 __attribute__((vector_size(16)));
typedef unsigned char C16 __attribute__((vector_size(16)));
typedef unsigned U4 __attribute__((vector_size(16)));

static int bad;
#define SAME(a, b) (__builtin_memcmp(&(a), &(b), sizeof(a)) == 0)

#define UNARY(NAME)                                                            \
	{                                                                      \
		F4 f = __builtin_elementwise_##NAME(x);                        \
		D2 d = __builtin_elementwise_##NAME(y);                        \
		double one = __builtin_elementwise_##NAME(y[1]);               \
		for (int i = 0; i < 4; i++) {                                  \
			float want = __builtin_##NAME##f(x[i]);                \
			float got = f[i];                                      \
			bad += !SAME(want, got) && want == want;               \
		}                                                              \
		double want = __builtin_##NAME(y[1]), got = d[1];              \
		bad += !SAME(want, got) || !SAME(want, one);                   \
	}
#define BINARY(NAME, FUNCTION)                                                 \
	{                                                                      \
		F4 f = __builtin_elementwise_##NAME(x, z);                     \
		for (int i = 0; i < 4; i++) {                                  \
			float want = __builtin_##FUNCTION##f(x[i], z[i]);      \
			float got = f[i];                                      \
			bad += !SAME(want, got);                               \
		}                                                              \
	}

__attribute__((noinline)) static void functions(F4 x, F4 z, D2 y)
{
	UNARY(acos) UNARY(asin) UNARY(atan) UNARY(ceil) UNARY(cos) UNARY(cosh)
	UNARY(exp) UNARY(exp10) UNARY(exp2) UNARY(floor) UNARY(log)
	UNARY(log10) UNARY(log2) UNARY(nearbyint) UNARY(rint) UNARY(round)
	UNARY(roundeven) UNARY(sin) UNARY(sinh) UNARY(sqrt) UNARY(tan)
	UNARY(tanh) UNARY(trunc)
	BINARY(atan2, atan2) BINARY(copysign, copysign) BINARY(fmod, fmod)
	BINARY(pow, pow) BINARY(maxnum, fmax) BINARY(minnum, fmin)
	F4 scaled = __builtin_elementwise_ldexp(x, (I4){1, 2, 3, -1});
	bad += scaled[0] != x[0] * 2 || scaled[3] != x[3] / 2;
	F4 same = __builtin_elementwise_canonicalize(x);
	bad += same[2] != x[2];
}

/* NaN and the zeros */
__attribute__((noinline)) static void extrema(float nan, float zero)
{
	F4 a = {nan, zero, 1, -zero}, b = {1, -zero, nan, zero};
	F4 most = __builtin_elementwise_maximum(a, b);
	F4 least = __builtin_elementwise_minimum(a, b);
	F4 number = __builtin_elementwise_maximumnum(a, b);
	F4 lesser = __builtin_elementwise_minimumnum(a, b);
	bad += most[0] == most[0] || most[2] == most[2] ||
	       __builtin_signbit(most[1]) || __builtin_signbit(most[3]);
	bad += least[0] == least[0] || !__builtin_signbit(least[1]) ||
	       !__builtin_signbit(least[3]);
	bad += number[0] != 1 || number[2] != 1 || __builtin_signbit(number[1]);
	bad += lesser[0] != 1 || lesser[2] != 1 || !__builtin_signbit(lesser[3]);
	float r = __builtin_reduce_maximum(a);
	bad += r == r;
	bad += __builtin_reduce_maximum((F4){-3, 7, zero, 2}) != 7;
	bad += __builtin_reduce_minimum((D4){-3, 7, zero, 2}) != -3;
}

__attribute__((noinline)) static void sums(D4 v, double start)
{
	/* in order: 1 is lost in 1e16, and stays when added after */
	bad += __builtin_reduce_in_order_fadd(v, start) !=
	       (((start + v[0]) + v[1]) + v[2]) + v[3];
	bad += __builtin_reduce_assoc_fadd((D4){1, 2, 3, 4}) != 10;
	bad += __builtin_reduce_assoc_fadd((D4){1, 2, 3, 4}, start) != start + 10;
	bad += !__builtin_signbit(__builtin_reduce_assoc_fadd(
		(D4){-0.0, -0.0, -0.0, -0.0}));
}

__attribute__((noinline)) static void integers(U4 a, U4 m, C16 c, L2 l)
{
	U4 dep = __builtin_elementwise_pdep(a, m);
	U4 ext = __builtin_elementwise_pext(a, m);
	U4 mul = __builtin_elementwise_clmul(a, m);
	C16 bytes = __builtin_elementwise_clmul(c, c);
	for (int i = 0; i < 4; i++) {
		unsigned d = 0, e = 0, p = 0, k = 0;
		for (int bit = 0; bit < 32; bit++) {
			if (m[i] >> bit & 1) {
				d |= (a[i] >> k & 1) << bit;
				e |= (a[i] >> bit & 1) << k++;
				p ^= a[i] << bit;
			}
		}
		bad += dep[i] != d || ext[i] != e || mul[i] != p;
	}
	bad += bytes[1] != 5 || bytes[2] != 0; /* 3 * 3, 16 * 16 */
	bad += __builtin_elementwise_pdep(5, -16) != 80;
	bad += __builtin_elementwise_popcount(l)[1] != 64;
	bad += __builtin_reduce_mul((I4){1, -2, 3, 4}) != -24;
}

int main(void)
{
	functions((F4){0.5f, -0.25f, 2.5f, 0.75f}, (F4){2, -3, 0.5f, 1},
		  (D2){0.125, 0.625});
	extrema(__builtin_nanf(""), 0);
	sums((D4){1e16, 1, -1e16, 1}, 3);
	integers((U4){0x12345678, ~0u, 5, 0}, (U4){0xf0f0, 0x80000001, ~0u, 7},
		 (C16){1, 3, 16}, (L2){1, -1});
	return bad;
}
