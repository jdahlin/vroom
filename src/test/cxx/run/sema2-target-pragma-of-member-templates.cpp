/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: cpu=x86_64, feature=avx2 */
/* [ext:clang_pragma_attribute]: the features reach each kind of instance, a
   member template of a class template's specialization too */
typedef long long V __attribute__((vector_size(32)));
typedef char C __attribute__((vector_size(32)));
#pragma clang attribute push(__attribute__((target("avx2"))), apply_to=function)
static inline __attribute__((always_inline, target("avx2"))) V plus(V a, V b) { return (V)__builtin_ia32_psadbw256((C)a, (C)b); }
template <class T> struct A {
  V v;
  V in(V b) const { return plus(v, b); }
  V out(V b) const;
  static V st(V a) { return plus(a, a); }
  template <class U> V tm(V b, U) const { return plus(v, b); }
  friend V fr(A a) { return plus(a.v, a.v); }
};
template <class T> V A<T>::out(V b) const { return plus(v, b); }
template <class T> V ft(V a, T) { return plus(a, a); }
struct N { V v; V in(V b) const { return plus(v, b); } };
int run() { A<int> a{V{1,2,3,4}}; N n{a.v}; V r = a.in(a.v) + a.out(a.v) + a.st(a.v) + a.tm(a.v, 1) + fr(a) + ft(a.v, 1) + n.in(a.v); return r[0]; }
#pragma clang attribute pop
int main() { return run(); }
