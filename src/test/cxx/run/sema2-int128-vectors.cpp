// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* [ext:gnu_vector_size] vectors of __int128: operators, conversions,
   shuffles, constants and how they are passed */
extern "C" int printf(const char*, ...);
typedef __int128 I; typedef unsigned __int128 U;
typedef I V1 __attribute__((vector_size(16)));
typedef I V2 __attribute__((vector_size(32)));
typedef U U2 __attribute__((vector_size(32)));
typedef long long L2 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
typedef I V4 __attribute__((vector_size(64)));
static void p(U v) { printf("%llx:%llx ", (unsigned long long)(v >> 64), (unsigned long long)v); }
static void q(V2 v) { p(v[0]); p(v[1]); printf("\n"); }
namespace constant {
constexpr I M = (I)((U)1 << 127);
constexpr V2 a = {M, (I)3 << 100};
constexpr V2 n = -a, c = ~a, nt = !a, s = V2{} + (I)((U)5 << 90), sh = __builtin_shufflevector(a, s, 1, 3), sr = a >> 100;
static_assert(n[0] == M && n[1] == -((I)3 << 100));
static_assert(c[0] == ~M && nt[0] == 0 && nt[1] == 0 && s[1] == (I)5 << 90 && sh[0] == a[1] && sh[1] == s[1]);
static_assert(sr[0] == -((I)1 << 27) && sr[1] == 3);
constexpr L2 l = __builtin_convertvector(a, L2);
constexpr V2 w = __builtin_convertvector(L2{-2, 7}, V2);
static_assert(l[0] == 0 && l[1] == 0 && w[0] == -2 && w[1] == 7);
constexpr U2 u = (U2)a / (U2)(V2{} + 7);
static_assert(u[1] == ((U)3 << 100) / 7 && (a > w)[0] == 0 && (a > w)[1] == -1);
}
__attribute__((noinline)) V2 add(V2 a, int k, V2 b) { return a + b * (I)k; }
__attribute__((noinline)) V1 one(V1 a, V1 b) { return a - b; }
__attribute__((noinline)) V4 four(V4 a, V1 x, V4 b) { a[3] += x[0]; return a ^ b; }
__attribute__((noinline)) U2 u(U2 a, U2 b) { q((V2)(a / b)); q((V2)(a % b)); q((V2)(a >> b)); return a << 3; }
struct S { V1 v; int t; }; 
#ifdef __x86_64__
__attribute__((noinline)) S s(S x) { x.v += x.v; x.t++; return x; }
#endif

V1 global = {(I)1 << 90}; V2 g2 = {-1, (I)7 << 100}; V2 c2 = {1, 2};
int main(int argc, char**) {
  I one_ = argc;
  V2 a = {(I)123456789 << 70, -5 * one_}, b = {3 * one_, -((I)1 << 100)};
  q(add(a, argc + 2, b)); q(a + b); q(a - b); q(a * b); q(a / b); q(a % b); q(a & b); q(a | b); q(a ^ b); q(-a); q(~a); q(+a); q(!a);
  q(a == b); q(a != b); q(a < b); q(a <= b); q(a > b); q(a >= b); q(a << 5); q(a >> 70); q(a + 3); q(100 - a);
  V2 c = a; c += b; q(c); c *= 3; q(c); c >>= 65; q(c); c[1] = 9; c[0] += c[1]; q(c);
  U2 ua = {(U)-1, (U)1 << 100}, ub = {(U)(7 * one_), 3}; q((V2)u(ua, ub));
  V1 x = {one_ << 80}, y = {one_}; p(one(x, y)[0]); printf("\n");
  V4 f = {1, 2, 3, 4 * one_}, g = {one_, one_, one_, one_}; V4 h = four(f, x, g); for (int i = 0; i < 4; i++) p(h[i]); printf("\n");
#ifdef __x86_64__
  S t = {{one_ << 100}, 5}; t = s(t); p(t.v[0]); printf("%d\n", t.t);
#endif
  p(global[0]); q(g2); q(c2);
  V2 zero = {}; q(zero); V2 sp = one_ + V2{}; q(sp); q(c2 ? a : b); q(__builtin_shufflevector(a, b, 3, 0)); q(__builtin_shufflevector(a, b, 1, 2));
  L2 l = {-3, argc}; V2 w = __builtin_convertvector(l, V2); q(w); D2 d = __builtin_convertvector(a, D2); printf("%g %g\n", d[0], d[1]);
  L2 nl = __builtin_convertvector(a, L2); printf("%lld %lld\n", nl[0], nl[1]); D2 dd = {1e30 * argc, -2.5}; q(__builtin_convertvector(dd, V2)); q((V2)__builtin_convertvector(__builtin_convertvector(a, U2), V2));
  V2* ptr = &a; (*ptr)[0] = 1; q(*ptr);
  printf("%d %d %d\n", (int)sizeof(V4), (int)sizeof(S), (int)sizeof(V2));
}
