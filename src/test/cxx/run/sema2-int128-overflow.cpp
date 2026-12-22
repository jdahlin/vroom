// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: os!=windows */
/* [impl.clang] the overflow builtins and bit counts with __int128 operands
   of mixed types, a hash of their answers */
extern "C" int printf(const char*, ...);
typedef __int128 I; typedef unsigned __int128 U;
static unsigned long long hash = 14695981039346656037ULL;
static void mix(unsigned long long v) { hash = (hash ^ v) * 1099511628211ULL; }
static void p(U v) { mix((unsigned long long)(v >> 64)); mix((unsigned long long)v); }
template<class A, class B, class R> void one(A a, B b) { R r; bool o = __builtin_add_overflow(a, b, &r); p((U)r); mix(o); o = __builtin_sub_overflow(a, b, &r); p((U)r); mix(o); o = __builtin_mul_overflow(a, b, &r); p((U)r); mix(o); }
template<class A, class B> void allr(A a, B b) { one<A,B,I>(a,b); one<A,B,U>(a,b); one<A,B,long long>(a,b); one<A,B,unsigned long long>(a,b); one<A,B,int>(a,b); one<A,B,unsigned>(a,b); one<A,B,signed char>(a,b); }
int main() {
  volatile int k = 1; I mx = (I)(((U)1 << 127) - 1), mn = -mx - 1; U um = (U)-1;
  I vi[] = {0, 1, -1, mx, mn, (I)1 << 64, -((I)1 << 70), 0x7fffffffffffffffLL, 12345};
  for (int i = 0; i < 9; i++) for (int j = 0; j < 9; j += k) { I a = vi[i], b = vi[j]; allr(a, b); allr((U)a, b); allr(a, (U)b); allr((long long)a, (U)b); allr((int)a, (unsigned long long)b); allr(a, (int)b); allr((U)a, (U)b); allr((long long)a, (long long)b); }
  constexpr I ce = [] { int r; bool o = __builtin_add_overflow((I)1 << 100, 1, &r); U u; o |= __builtin_mul_overflow((I)-1, (U)3, &u); return (I)o + r + (I)u; }(); p(ce); printf("%llx\n", hash);
  for (int j = 0; j < 9; j++) { U x = (U)vi[j]; mix(__builtin_popcountg(x)); mix(__builtin_clzg(x, 200)); mix(__builtin_ctzg(x, 300)); p(__builtin_bitreverse64((unsigned long long)x)); }
  static_assert(__builtin_popcountg((U)-1) == 128 && __builtin_clzg((U)1) == 127 && __builtin_ctzg((U)1 << 100) == 100);
  printf("%llx\n", hash);
}
