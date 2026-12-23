/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.arg]/2, [temp.deduct]/2: explicit arguments of another kind than a
// template's parameters drop that candidate: true, false, nullptr, this and
// the name of a value for a type parameter, a type for a value parameter
struct S {
  int n = 0;
  template <class I> void con(I, I, int) { n = 100; }
  template <bool B> void con(const char *, int k) { n = k + B; }
  S() {}
  S(const S &s) { con<true>("", s.n); }
  template <class T> int of(int) { return 1; }
  template <S *P> int of(long) { return 2 + P->n; }
  template <int *P> int null(int) { return 3; }
  template <class T> int null(long) { return 4; }
  int test() { return null<nullptr>(0); }
};
template <class T> int f(int) { return 10; }
template <int N> int f(long) { return 20 + N; }
constexpr int n = 5;
S object;
int main() {
  S a;
  a.n = 4;
  S b(a);
  if (b.n != 5) return 1;
  if (f<n>(0) != 25 || f<int>(0) != 10 || f<false ? 1 : 2>(0) != 22) return 2;
  if (object.of<&object>(0) != 2 || object.of<int>(0) != 1 || a.test() != 3) return 3;
  return 0;
}
