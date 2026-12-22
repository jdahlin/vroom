/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [ext:gnu_int128] __int128: constants, static objects, operators,
   conversions, the calling convention, va_arg, exceptions, switch */
#include <stdarg.h>
extern "C" int printf(const char *, ...);
typedef __int128 i128; typedef unsigned __int128 u128;
struct S { char c; i128 v; int t; };
i128 G = 5; u128 H = (u128)1 << 100; i128 NEG = -7;
i128 dyn(); i128 D = dyn(); i128 dyn() { return G * 3; }
S gs = {1, 2, 3};
i128 arr[3] = {1, -2, (i128)3 << 70};
static void pr(u128 v) { printf("%016llx%016llx\n", (unsigned long long)(v >> 64), (unsigned long long)v); }
__attribute__((noinline)) i128 add5(long a, long b, long c, long d, long e, i128 x, long f, i128 y) { return x + y + a + b + c + d + e + f; }
__attribute__((noinline)) S make(i128 v) { S s; s.c = 'x'; s.v = v; s.t = 9; return s; }
struct P { i128 a, b; };
__attribute__((noinline)) P swap(P p) { return {p.b, p.a}; }
__attribute__((noinline)) void values(volatile int *src) {
  i128 a = *src; i128 b = *(src+1); u128 c = (u128)a; u128 d = (u128)b;
  pr(a + b); pr(a - b); pr(a * b); pr(a / b); pr(a % b); pr(c / d); pr(c % d);
  pr(a & b); pr(a | b); pr(a ^ b); pr(~a); pr(-a); pr(+a); pr(-b);
  int sh[] = {0, 1, 63, 64, 65, 127}; for (int s : sh) { pr(c << s); pr(c >> s); pr(a >> s); pr(a << (i128)s); }
  printf("%d%d%d%d%d%d %d%d%d%d\n", a < b, a > b, a <= b, a >= b, a == b, a != b, c < d, c > d, c <= d, c >= d);
  printf("%d %d %d %d %d\n", (int)a, (short)b, (bool)a, !b, (long)(a*b) > 0);
  printf("%g %g %g %g\n", (double)a, (float)b, (double)c, (float)d);
  double dd = a * 1.5; i128 fd = (i128)dd; u128 fu = (u128)(float)(c >> 3); pr(fd); pr(fu);
  long long ll = b; unsigned u = a; printf("%lld %u\n", ll, u);

  i128 x = a; x += b; pr(x); x -= b; pr(x); x *= b; pr(x); x /= b; pr(x); x %= b; pr(x); x = a; x <<= 3; pr(x); x >>= 2; pr(x); x &= b; pr(x); x |= a; pr(x); x ^= b; pr(x);
  int n = 100; n += b; printf("%d\n", n); n = 3; n <<= (i128)4; printf("%d\n", n);
  x = a; pr(x++); pr(x); pr(++x); pr(x--); pr(--x);
  pr((x = b, x + 1)); pr(a ? b : 0); pr(b ?: a);
  if (a) printf("t\n"); while (b - b) {}
  volatile i128 v = a; v += 1; pr(v); v = v + b; pr(v);
}
void main1() {
  volatile int src[2] = {-100000, 7};
  values(src);
  volatile int src2[2] = {0x7fffffff, -3}; values(src2);
  pr(G); pr(H); pr(NEG); pr(D); pr(gs.v); pr(arr[1]); pr(arr[2]);
  pr(add5(1,2,3,4,5,(i128)1 << 90,6,-1));
  S s = make((i128)-1 << 3); pr(s.v); printf("%c %d %zu %zu %zu\n", s.c, s.t, sizeof(S), alignof(S), alignof(i128));
  P p = swap({1, (i128)2 << 64}); pr(p.a); pr(p.b);
  i128 *h = new i128(4); pr(*h); delete h;
  i128 z{}; pr(z); i128 lam = [=](i128 q) { return q + G; }(z + 1); pr(lam);
  static i128 st = G + 1; pr(st);
  constexpr i128 K = (i128)1 << 80; pr(K); static_assert(K >> 80 == 1);
}

static void pr2(u128 v) { printf("%016llx%016llx\n", (unsigned long long)(v >> 64), (unsigned long long)v); }
void thr(int k) { if (k) throw (i128)-5; throw (u128)7; }
i128 va(int n, ...) { va_list a; va_start(a, n); i128 s = 0; for (int i = 0; i < n; i++) s += va_arg(a, i128); va_end(a); return s; }

template <class T> T twice(T v) { return v + v; }
void f(long) { printf("long\n"); } void f(i128) { printf("i128\n"); } void f(u128) { printf("u128\n"); }
struct B { u128 a : 100; u128 b : 28; i128 c; };
enum E { big = 100 };
int sw(i128 v) { switch (v) { case 1: return 1; case -1: return 2; default: return 3; } }
constexpr i128 fact(int n) { i128 r = 1; for (int i = 2; i <= n; i++) r *= i; return r; }
constexpr i128 F30 = fact(30);
static_assert(F30 > ((i128)1 << 100));
static_assert((u128)-1 >> 127 == 1);
void main2() {
  for (int k = 0; k < 2; k++) try { thr(k); } catch (i128 v) { pr2(v); } catch (u128 v) { pr2(v); }
  pr2(va(3, (i128)1, (i128)2 << 80, (i128)-3));
  
  pr2(twice((i128)21)); pr2(twice((u128)1 << 126));
  f(1l); f((i128)1); f((u128)1);
  pr2(F30); pr2(fact(33));
  printf("%zu %zu %d %d %d\n", sizeof(u128), alignof(E), (int)sizeof(E), sw(1) + sw(-1) * 10 + sw(5) * 100, __is_integral(i128));
}

int main() { main1(); main2(); return 0; }
