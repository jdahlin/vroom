/* vcc-flags: -O3 */
/* The loop vectorizer on 8-byte lanes (f64x2, i64x2; VIR at -O3): as vir_vec_loops.c, every loop
   at the trip counts 0-9 and 37, the arrays and the result printed, clang's scalar result the
   reference.  Two lanes change every constant of the transformation (a remainder of 0-1, a
   dependence of 1 iteration is the only short one, 8-byte strides, no 64-bit multiply), and a
   loop that mixes 4- and 8-byte data must stay scalar. */
#include <stdio.h>
#define NI __attribute__((noinline))
#define N 64
/* (8 bytes on every target) */
typedef long long i64;
typedef unsigned long long u64;

double a[N], b[N], c[N];
i64 la[N], lb[N], lc[N];
float fa[N];
int ia[N];
double gs = 2.5;

static void init(void)
{
	for (int i = 0; i < N; i++) {
		a[i] = i * 0.5 + 1, b[i] = (N - i) * 0.25, c[i] = (i % 7) - 3.0;
		la[i] = (i64)i * 3000000000L - 20, lb[i] = 100 - (i64)i * 7, lc[i] = i ^ 0x5555555555L;
		fa[i] = (float)i, ia[i] = i * 2;
	}
}

static void dump(const char *name, int n, i64 r)
{
	double s = 0, t = 0;
	i64 u = 0;

	for (int i = 0; i < N; i++)
		s += a[i] * (i + 1), t += c[i] * (i + 1) + fa[i], u += la[i] % 1000003 * (i + 1) + lb[i] + ia[i];
	printf("%s %d: %.6f %.6f %lld %lld\n", name, n, s, t, u, r);
}

NI i64 d_add(int n) { for (int i = 0; i < n; i++) a[i + 8] = b[i + 8] + c[i + 8]; return 0; }
NI i64 d_ops(int n) { for (int i = 0; i < n; i++) a[i + 8] = (b[i + 8] * c[i + 8] - a[i + 8]) / (c[i + 8] * c[i + 8] + 1) + gs; return 0; }
NI i64 d_down(int n) { for (int i = n - 1; i >= 0; i--) a[i + 8] = b[i + 8] * 3; return 0; }
NI i64 d_rev(int n) { for (int i = 0; i < n; i++) a[i + 8] = b[50 - i]; return 0; }
#define DIST(K, nm) NI i64 nm(int n) { for (int i = 0; i < n; i++) a[i + 8] = a[i + 8 + (K)] + b[i + 8]; return 0; }
DIST(-3, d_dm3) DIST(-2, d_dm2) DIST(-1, d_dm1) DIST(1, d_dp1) DIST(2, d_dp2)
NI i64 d_stst(int n) { for (int i = 0; i < n; i++) { a[i + 9] = b[i + 8]; a[i + 8] = c[i + 8]; } return 0; }
NI i64 d_stst2(int n) { for (int i = 0; i < n; i++) { a[i + 8] = b[i + 8]; a[i + 9] = c[i + 8]; } return 0; }
NI i64 d_sel(int n) { for (int i = 0; i < n; i++) a[i + 8] = b[i + 8] > c[i + 8] * 4 ? b[i + 8] : -c[i + 8]; return 0; }
NI i64 d_fsum(int n) { double s = 0; for (int i = 0; i < n; i++) s += b[i + 8] * 0.1; return (i64)(s * 1000); }
NI i64 d_param(double *p, const double *q, int n) { for (int i = 0; i < n; i++) p[i] = q[i] * 0.5 + 1; return 0; }
NI i64 d_size(u64 n) { for (u64 i = 0; i < n; i++) a[i] = b[i] - c[i]; return 0; }
NI i64 d_mixf(int n) { for (int i = 0; i < n; i++) a[i + 8] = (double)fa[i + 8] + b[i + 8]; return 0; }	/* (float and double: scalar) */
NI i64 d_mixi(int n) { for (int i = 0; i < n; i++) a[i + 8] = b[i + 8] * (double)ia[i + 8]; return 0; }	/* (int data in a double loop: scalar) */
NI i64 d_mixs(int n) { for (int i = 0; i < n; i++) { a[i + 8] = b[i + 8]; fa[i + 8] = 1; } return 0; }	/* (two store widths: scalar) */
NI i64 l_add(int n) { for (int i = 0; i < n; i++) la[i + 8] = lb[i + 8] + lc[i + 8] - (lb[i + 8] & 0xff00); return 0; }
NI i64 l_bits(int n) { for (int i = 0; i < n; i++) la[i + 8] = (lb[i + 8] ^ lc[i + 8]) | ~lc[i + 8]; return 0; }
NI i64 l_neg(int n) { for (int i = 0; i < n; i++) la[i + 8] = -lb[i + 8]; return 0; }
NI i64 l_mul(int n) { for (int i = 0; i < n; i++) la[i + 8] = lb[i + 8] * lc[i + 8]; return 0; }	/* (no 64-bit multiply: scalar) */
NI i64 l_iota(i64 n) { for (i64 i = 0; i < n; i++) la[i + 8] = i * 5 - 2; return 0; }
NI i64 l_iota1(i64 n) { for (i64 i = 0; i < n; i++) la[i + 8] = i + lb[i + 8]; return 0; }
NI i64 l_sum(int n) { i64 s = 7; for (int i = 0; i < n; i++) s += lb[i + 8] ^ lc[i + 8]; return s; }
NI i64 l_sum2(int n) { i64 s = 0, t = 1; for (int i = 0; i < n; i++) { s += lb[i + 8]; t -= lc[i + 8]; la[i + 8] = lb[i + 8]; } return s * 3 + t; }
NI i64 l_sel(int n) { for (int i = 0; i < n; i++) la[i + 8] = lb[i + 8] < lc[i + 8] ? lc[i + 8] : lb[i + 8] + 9; return 0; }
NI i64 l_usel(int n) { for (int i = 0; i < n; i++) la[i + 8] = (u64)lb[i + 8] >= (u64)la[i + 8] ? 1 : lc[i + 8]; return 0; }
NI i64 l_tod(i64 n) { for (i64 i = 0; i < n; i++) a[i + 8] = (double)lb[i + 8] + (double)i; return 0; }
NI i64 l_down(int n) { for (int i = n; i > 0; i--) la[i + 8] = lb[i + 7] + lc[i + 9]; return 0; }
/* more f64x2 values live than registers */
double gv[26] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26 };
NI i64 d_spill(int n)
{
	for (int i = 0; i < n; i++) {
		double x = b[i + 8], y = c[i + 8];

		a[i + 8] = (x * gv[0] + y * gv[1]) * gv[2] + (x * gv[3] - y * gv[4]) * gv[5] + (x * gv[6] + y * gv[7]) * gv[8] +
			   (x * gv[9] - y * gv[10]) * gv[11] + (x * gv[12] + y * gv[13]) * gv[14] + (x * gv[15] - y * gv[16]) * gv[17] +
			   (x * gv[18] + y * gv[19]) * gv[20] + (x * gv[21] - y * gv[22]) * gv[23] + (x * gv[24] + y * gv[25]);
	}
	return 0;
}

/* selects the if-conversion makes, on 64-bit lanes */
#define FSEL(nm, OP) NI i64 nm(int n) { for (int i = 0; i < n; i++) { double x = b[i + 8], y = c[i + 8] * 4; a[i + 8] = x OP y ? x : y; } return 0; }
FSEL(s_flt, <) FSEL(s_fle, <=) FSEL(s_fgt, >) FSEL(s_fge, >=) FSEL(s_feq, ==) FSEL(s_fne, !=)
#define ISEL(nm, T, OP) NI i64 nm(int n) { for (int i = 0; i < n; i++) { T x = (T)lb[i + 8], y = (T)lc[i + 8] - 50; la[i + 8] = x OP y ? (i64)x : (i64)y + 1; } return 0; }
ISEL(s_ilt, i64, <) ISEL(s_ile, i64, <=) ISEL(s_igt, i64, >) ISEL(s_ige, i64, >=) ISEL(s_ieq, i64, ==) ISEL(s_ine, i64, !=)
ISEL(s_ult, u64, <) ISEL(s_ule, u64, <=) ISEL(s_ugt, u64, >) ISEL(s_uge, u64, >=)
NI i64 s_fi(int n) { for (int i = 0; i < n; i++) { i64 x = lb[i + 8], y = lc[i + 8]; la[i + 8] = b[i + 8] > 9 ? x : y; } return 0; }
NI i64 s_nan(int n) { b[10] = __builtin_nan(""); c[13] = __builtin_nan(""); for (int i = 0; i < n; i++) { double x = b[i + 8], y = c[i + 8]; a[i + 8] = x < y ? 1.0 : x != y ? 2.0 : 3.0; } b[10] = c[13] = 0; return 0; }

/* the int index as a double (widened lane by lane), pointers and != as the loop's control */
NI i64 x_idx(int n) { for (int i = 0; i < n; i++) a[i + 8] = b[i + 8] * (double)i + (double)(3 - i); return 0; }
NI i64 x_idxd(int n) { for (int i = n - 1; i >= 0; i--) a[i + 8] = (double)i * 0.25; return 0; }
NI i64 x_ptr(double *p, const double *end, const double *q) { for (; p != end; p++, q++) *p = *q + 0.5; return 0; }
NI i64 x_plt(int n) { for (i64 *p = la + 8, *q = lb + 8; p < la + 8 + n; p++, q++) *p = *q ^ 0x1234567890L; return 0; }
static i64 r_xptr(int n) { return x_ptr(a + 8, a + 8 + n, b + 8); }

static i64 r_param(int n) { return d_param(a + 8, b + 8, n); }
static i64 r_param2(int n) { return d_param(a + 9, a + 8, n); }	/* (overlapping: the scalar order) */
static i64 r_param3(int n) { return d_param(a + 8, a + 9, n); }
static i64 r_size(int n) { return d_size((u64)n); }
static i64 r_iota(int n) { return l_iota(n); }
static i64 r_iota1(int n) { return l_iota1(n); }
static i64 r_tod(int n) { return l_tod(n); }

int main(void)
{
	static const struct { const char *name; i64 (*f)(int); } t[] = {
#define T(f) { #f, f }
		T(d_add), T(d_ops), T(d_down), T(d_rev), T(d_dm3), T(d_dm2), T(d_dm1), T(d_dp1), T(d_dp2), T(d_stst), T(d_stst2),
		T(d_sel), T(d_fsum), T(r_param), T(r_param2), T(r_param3), T(r_size), T(d_mixf), T(d_mixi), T(d_mixs), T(l_add),
		T(l_bits), T(l_neg), T(l_mul), T(r_iota), T(r_iota1), T(l_sum), T(l_sum2), T(l_sel), T(l_usel), T(r_tod), T(l_down),
		T(x_idx), T(x_idxd), T(r_xptr), T(x_plt), T(d_spill), T(s_flt), T(s_fle), T(s_fgt), T(s_fge), T(s_feq), T(s_fne), T(s_ilt), T(s_ile), T(s_igt), T(s_ige), T(s_ieq),
		T(s_ine), T(s_ult), T(s_ule), T(s_ugt), T(s_uge), T(s_fi), T(s_nan),
	};
	static const int ns[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 37 };

	for (unsigned k = 0; k < sizeof t / sizeof *t; k++)
		for (unsigned j = 0; j < sizeof ns / sizeof *ns; j++) {
			init();
			dump(t[k].name, ns[j], t[k].f(ns[j]));
		}
	return 0;
}
