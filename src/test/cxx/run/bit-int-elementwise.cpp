//% requires arch=x86_64
//% flags -std=c++23
/* [ext:clang_builtin_functions]: elementwise builtins of _BitInt, whose
   values at run time are the constant evaluator's */
#define CHECK(T, A, B) { \
  constexpr T a = A, b = B; volatile T u = a, v = b; T p = u, q = v; \
  constexpr T c1 = __builtin_elementwise_add_sat(a, b), c2 = __builtin_elementwise_sub_sat(a, b), \
    c3 = __builtin_elementwise_min(a, b), c4 = __builtin_elementwise_max(a, b); \
  if (__builtin_elementwise_add_sat(p, q) != c1) return __LINE__; \
  if (__builtin_elementwise_sub_sat(p, q) != c2) return __LINE__ + 1000; \
  if (__builtin_elementwise_min(p, q) != c3) return __LINE__ + 2000; \
  if (__builtin_elementwise_max(p, q) != c4) return __LINE__ + 3000; }
template <int N> constexpr _BitInt(N) smax = (((_BitInt(N))1 << (N - 2)) - 1) * 2 + 1;
template <int N> constexpr _BitInt(N) smin = -smax<N> - 1;
template <int N> constexpr unsigned _BitInt(N) umax = ~(unsigned _BitInt(N))0;
template <int N> int test() {
  using S = _BitInt(N); using U = unsigned _BitInt(N);
  static_assert(__builtin_elementwise_add_sat(smax<N>, S(1)) == smax<N>);
  static_assert(__builtin_elementwise_sub_sat(smin<N>, S(1)) == smin<N>);
  static_assert(__builtin_elementwise_sub_sat(S(0), smin<N>) == smax<N>);
  static_assert(__builtin_elementwise_add_sat(smin<N>, smin<N>) == smin<N>);
  static_assert(__builtin_elementwise_add_sat(umax<N>, U(1)) == umax<N>);
  static_assert(__builtin_elementwise_sub_sat(U(3), U(4)) == U(0));
  static_assert(__builtin_elementwise_add_sat(S(3), S(-4)) == S(-1));
  CHECK(S, smax<N>, 1) CHECK(S, smin<N>, -1) CHECK(S, 0, smin<N>) CHECK(S, smin<N>, smin<N>)
  CHECK(S, 5, -7) CHECK(S, -1, smax<N>) CHECK(S, smin<N>, smax<N>) CHECK(S, smax<N>, smin<N>)
  CHECK(U, umax<N>, 1) CHECK(U, 1, umax<N>) CHECK(U, 0, 1) CHECK(U, umax<N>, umax<N>) CHECK(U, umax<N> - 5, 5)
  volatile S n = -5; S m = n; if (__builtin_elementwise_abs(m) != 5) return __LINE__;
  static_assert(__builtin_elementwise_abs(S(-5)) == 5);
  return 0;
}
int main() {
  if (int r = test<7>()) return 1;
  if (int r = test<8>()) return 2;
  if (int r = test<33>()) return 3;
  if (int r = test<64>()) return 4;
  if (int r = test<65>()) return 5;
  if (int r = test<100>()) return 6;
  if (int r = test<128>()) return 7;
  if (int r = test<129>()) return 8;
  if (int r = test<192>()) return 9;
  if (int r = test<200>()) return 10;
  if (int r = test<1000>()) return 11;
}
