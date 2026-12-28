//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long): its sums overflow an int
/* Results in memory (leaf functions, calls, loops that need every register, recursion, alloca,
   the address read from the returned pointer), and vectors loaded, built and stored by halves. */
/* cxx-run-requires: os!=windows */
extern "C" int printf(const char *, ...);
#define N [[gnu::noinline]]
typedef float V4 __attribute__((vector_size(16)));
typedef float V2 __attribute__((vector_size(8)));
typedef double D2 __attribute__((vector_size(16)));
typedef long L2 __attribute__((vector_size(16)));
typedef int I4 __attribute__((vector_size(16)));
struct Big { long a[5]; };
struct Rect { float l, t, r, b; };
N Big leaf(long x) { return {{x, x + 1, 2, 3, 4}}; }
N Big calls(long x) { Big b = leaf(x * 2); b.a[1] += leaf(x).a[1]; return b; }
N Big busy(const long *p, int n) { long a = 0, b = 1, c = 2, d = 3, e = 4, f = 5, g = 6, h = 7, i = 8; for (int k = 0; k < n; k++) { a += p[k]; b ^= a; c += b * 3; d -= c; e += d ^ a; f ^= e; g += f; h -= g; i += h ^ b; } return {{a + f, b + g, c + h, d + i, e}}; }
N Big divide(long x, long y) { return {{x / y, x % y, x << (y & 7), x >> (y & 7), y}}; }
N Big recurse(int n) { if (n <= 0) return leaf(n); Big b = recurse(n - 1); b.a[2] += b.a[0] * n; return b; }
N Big dynamic(int n) { long *t = (long *)__builtin_alloca((n + 1) * 8); for (int i = 0; i <= n; i++) t[i] = i * n; return {{t[0], t[n], t[n / 2], n, 1}}; }
N Big either(const Big &x, const Big &y, bool c) { return c ? x : y; }
N V4 splat(const void *p) { long v; __builtin_memcpy(&v, p, 8); return (V4)(L2){v, v}; }
N I4 words(const int *p) { int v = *p; return (I4){v, v, v, v}; }
N L2 mixed(const long *p, long x) { L2 v = {*p, x}; v[0] += 1; return v; }
N D2 pair(const double *p, const double *q) { D2 v = {0, 0}; v[1] = *q; v[0] = *p; return v; }
N void tail(float *d, const float *s, V4 k) { V4 v; __builtin_memcpy(&v, s, 8); v = v * k; __builtin_memcpy(d, &v, 8); }
N Rect corners(V2 a, V2 b) { Rect r; V2 lo = a + b, hi = a - b; __builtin_memcpy(&r.l, &lo, 8); __builtin_memcpy(&r.r, &hi, 8); return r; }
N void backwards(double *p, double a, double b) { p[1] = a * b; p[0] = a - b; }
N double between(double *p, double a, double b) { p[0] = a * b; double r = p[0] + p[1]; p[1] = a - b; return r; }
N bool same(float x) { float p = x * 0; return p == p; }
N int branch(double x) { if (x == x) return 1; return 2; }
N int bits(int a, int b, unsigned c) { int r = (a ^ b) != 0; r += ((a | (int)c) == 0) * 2; if ((a ^ (int)c) < 0) r += 4; return r; }
void show(const Big &b) { for (long v : b.a) printf("%ld ", v); printf("\n"); }
int main()
{
    long l[7] = {3, -4, 5, 1l << 40, -9, 77, 2}; float f[4] = {1.5f, -2, 3, 4}; double d[4] = {1, 2.5, -3, 8}; int i[2] = {-7, 9};
    show(leaf(9)); show(calls(-5)); show(busy(l, 7)); show(busy(l, 0)); show(divide(-1000, 7)); show(recurse(6)); show(dynamic(9));
    show(either(leaf(1), leaf(2), l[0] > 4)); show(either(leaf(1), leaf(2), l[0] < 4));
    V4 s = splat(f + 1); I4 w = words(i); L2 m = mixed(l + 1, 6); D2 p = pair(d + 1, d + 3);
    printf("%g %g %g %g %d %d %ld %ld %g %g\n", s[0], s[1], s[2], s[3], w[0], w[3], m[0], m[1], p[0], p[1]);
    tail(f + 2, f, (V4){2, 3, 4, 5}); Rect r = corners((V2){1, 2}, (V2){10, 20});
    printf("%g %g %g %g | %g %g %g %g\n", f[0], f[1], f[2], f[3], r.l, r.t, r.r, r.b);
    backwards(d, 3, 4); printf("%g %g ", d[0], d[1]); printf("%g ", between(d + 1, 5, 6)); printf("%g %g\n", d[1], d[2]);
    const float inf = __builtin_inff(); const double nan = __builtin_nan("");
    printf("%d %d %d %d ", same(3), same(inf), branch(nan), branch(2)); printf("%d %d %d %d\n", bits(1, 1, 0), bits(0, 0, 0), bits(-1, 3, 5), bits(5, 6, 1u << 31));
}
