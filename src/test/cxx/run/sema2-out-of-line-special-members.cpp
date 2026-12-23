/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.mem.func], [temp.mem], [temp.spec.partial.member]: constructors,
// delegating ones and constructor templates, destructors, conversion
// functions, members of member classes, of member class templates and of
// partial specializations, and overloads apart by requires-clauses, defined
// outside their classes
namespace constructors {
template<class T, int N> struct S {
  int v;
  S();
  S(T);
  template<class U> S(U, U, char);
  template<class U> S(U, int (&)[N]);
  template<int M> S(int (&)[M], int (&)[N + M]) noexcept(M > 0);
  S(T, T);
  S(int, int, int) noexcept(sizeof(T) > 0);
};
template<class T, int N> S<T,N>::S() : S(T(1)) {}
template<class T, int N> S<T,N>::S(T t) : v(t) {}
template<class T, int N> template<class U> S<T,N>::S(U a, U b, char) : S(T(a + b)) {}
template<class T, int N> template<class U> S<T,N>::S(U a, int (&r)[N]) : S(static_cast<T>(a) + r[0]) {}
template<class T, int N> template<int M> S<T,N>::S(int (&a)[M], int (&b)[N + M]) noexcept(M > 0) : v(a[0] + b[0]) {}
template<class T, int N> S<T,N>::S(T a, T b) : S(a * b) {}
template<class T, int N> S<T,N>::S(int a, int b, int c) noexcept(sizeof(T) > 0) : S(T(a + b + c)) {}
int run() {
  S<long, 2> a, b(3L, 4L), c('a', 'b', 'x'); int two[2] = {5, 6}; int three[3] = {7,0,0}; int one[1] = {1};
  S<long, 2> d(1.5, two), e(one, three), f(1, 2, 3);
  return a.v == 1 && b.v == 12 && c.v == 195 && d.v == 6 && e.v == 8 && f.v == 6 ? 0 : 1;
}
}
namespace destructors {
template<class T, int N> struct S {
  static inline int d = 0;
  ~S() noexcept(N > 0);
};
template<class T, int N> S<T, N>::~S() noexcept(N > 0) { d++; }
template<class T> struct V { virtual ~V(); };
template<class T> V<T>::~V() = default;
template<class T> struct W { W(); W(const W&); W& operator=(const W&); ~W(); };
template<class T> W<T>::W() = default;
template<class T> W<T>::W(const W&) = default;
template<class T> W<T>& W<T>::operator=(const W&) = default;
template<class T> inline W<T>::~W() {}
int run() { { S<int, 1> s; } V<int> v; W<int> a, b(a); b = a; return S<int,1>::d - 1; }
}
namespace conversions {
template<class T, int N> struct S {
  using U = T;
  operator T() const;
  operator T*() noexcept(sizeof(T) > 1);
  explicit operator bool() const;

  template<class X> operator X&();
  int v = 0;
};
template<class T, int N> S<T,N>::operator T() const { return N; }
template<class T, int N> S<T,N>::operator T*() noexcept(sizeof(T) > 1) { return nullptr; }
template<class T, int N> S<T,N>::operator bool() const { return true; }

template<class T, int N> template<class X> S<T,N>::operator X&() { static X x = X(); return x; }
int run() { S<long, 3> s; long a = static_cast<const S<long,3>&>(s); long* p = s; bool b(static_cast<const S<long,3>&>(s)); char& c = s; return a == 3 && !p && b && c == 0 ? 0 : 1; }
}
namespace nested {
template<class T, int N> struct O {
  struct I {
    int v;
    I();
    ~I();
    template<class U> int m(U, T);
    template<class U> int m(U*, T);
    struct J { static int s; int f(T (&)[N]); int f(T); };
  };
  template<class U> struct M { int g(U, T) const; int g(U, U) const; };
  template<class U> static int h(U, decltype(T() + N));
  template<class U> static int h(U*, decltype(T() + N));
};
template<class T, int N> O<T,N>::I::I() : v(N) {}
template<class T, int N> O<T,N>::I::~I() {}
template<class T, int N> template<class U> int O<T,N>::I::m(U u, T t) { return u + t; }
template<class T, int N> template<class U> int O<T,N>::I::m(U* u, T t) { return *u - t; }
template<class T, int N> int O<T,N>::I::J::s = N * 2;
template<class T, int N> int O<T,N>::I::J::f(T (&a)[N]) { return a[0]; }
template<class T, int N> int O<T,N>::I::J::f(T a) { return a + 1; }
template<class T, int N> template<class U> int O<T,N>::M<U>::g(U u, T t) const { return u + t + N; }
template<class T, int N> template<class U> int O<T,N>::M<U>::g(U u, U t) const { return u - t; }
template<class T, int N> template<class U> int O<T,N>::h(U u, decltype(T() + N) x) { return u + x; }
template<class T, int N> template<class U> int O<T,N>::h(U* u, decltype(T() + N) x) { return *u * x; }
int run() {
  O<long, 2>::I i; int seven = 7; long arr[2] = {9, 0}; O<long,2>::I::J j; O<long,2>::M<int> m;
  return i.v == 2 && i.m(1, 2) == 3 && i.m(&seven, 2) == 5 && O<long,2>::I::J::s == 4 && j.f(arr) == 9 && j.f(1L) == 2
    && m.g(1, 2L) == 5 && m.g(5, 1) == 4 && O<long,2>::h(1, 2) == 3 && O<long,2>::h(&seven, 3) == 21 ? 0 : 1;
}
}
namespace partial {
template<class T, int N> struct S { int f() { return 0; } };
template<class T, int N> struct S<T*, N> {
  int v;
  static int s;
  S();
  S(T (&)[N]);
  S(T (&)[N + 1]);
  ~S() noexcept(N > 0);
  operator T() const;
  int f(T) noexcept(N > 1);
  int f(T (&)[N]);
  auto g(T) -> decltype(T() + N);
  template<class U> int h(U, T);
  struct I { int k(T); };
  int r(T) requires (N > 1);
  int r(T) requires (N <= 1);
};
template<class T, int N> int S<T*, N>::s = N;
template<class T, int N> S<T*, N>::S() : v(N) {}
template<class T, int N> S<T*, N>::S(T (&a)[N]) : v(a[0]) {}
template<class T, int N> S<T*, N>::S(T (&a)[N + 1]) : v(a[N]) {}
template<class T, int N> S<T*, N>::~S() noexcept(N > 0) {}
template<class T, int N> S<T*, N>::operator T() const { return v; }
template<class T, int N> int S<T*, N>::f(T x) noexcept(N > 1) { return x; }
template<class T, int N> int S<T*, N>::f(T (&a)[N]) { return a[0] * 2; }
template<class T, int N> auto S<T*, N>::g(T x) -> decltype(T() + N) { return x + N; }
template<class T, int N> template<class U> int S<T*, N>::h(U u, T t) { return u + t; }
template<class T, int N> int S<T*, N>::I::k(T t) { return t + N; }
template<class T, int N> int S<T*, N>::r(T t) requires (N > 1) { return t + 1; }
template<class T, int N> int S<T*, N>::r(T t) requires (N <= 1) { return t - 1; }
int run() { long a[2] = {3, 0}, b[3] = {0, 0, 9}; S<long*, 2> x, y(a), z(b); S<long*,2>::I i; long q = y;
  return x.v == 2 && y.v == 3 && z.v == 9 && q == 3 && x.f(5L) == 5 && x.f(a) == 6 && x.g(1) == 3 && x.h(1, 2) == 3 && i.k(1) == 3 && x.r(5) == 6 && S<long*,2>::s == 2 ? 0 : 1; }
}
namespace constrained {
template<class T> struct S {
  int f(T) requires (sizeof(T) > 1);
  int f(T) requires (sizeof(T) == 1);
  S(T) requires (sizeof(T) > 1);
  S(T) requires (sizeof(T) == 1);
  int g(int) const&;
  int g(int) &&;
  auto h(T) noexcept(noexcept(T())) -> decltype(sizeof(T));
  template<class U> requires (sizeof(U) > 1) int k(U);
  template<class U> requires (sizeof(U) == 1) int k(U);
  template<class U> int l(U) requires (sizeof(U) > sizeof(T));
  template<class U> int l(U) requires (sizeof(U) <= sizeof(T));
  int n = 0;
};
template<class T> int S<T>::f(T) requires (sizeof(T) > 1) { return 1; }
template<class T> int S<T>::f(T) requires (sizeof(T) == 1) { return 2; }
template<class T> S<T>::S(T) requires (sizeof(T) > 1) : n(3) {}
template<class T> S<T>::S(T) requires (sizeof(T) == 1) : n(4) {}
template<class T> int S<T>::g(int) const& { return 5; }
template<class T> int S<T>::g(int) && { return 6; }
template<class T> auto S<T>::h(T) noexcept(noexcept(T())) -> decltype(sizeof(T)) { return sizeof(T); }
template<class T> template<class U> requires (sizeof(U) > 1) int S<T>::k(U) { return 7; }
template<class T> template<class U> requires (sizeof(U) == 1) int S<T>::k(U) { return 8; }
template<class T> template<class U> int S<T>::l(U) requires (sizeof(U) > sizeof(T)) { return 9; }
template<class T> template<class U> int S<T>::l(U) requires (sizeof(U) <= sizeof(T)) { return 10; }
int run() { S<int> a(1); S<char> b('a');
  return a.f(1) == 1 && b.f('a') == 2 && a.n == 3 && b.n == 4 && a.g(0) == 5 && S<int>(1).g(0) == 6 && a.h(1) == 4 && a.k(1) == 7 && a.k('a') == 8 && a.l(1LL) == 9 && a.l(1) == 10 ? 0 : 1; }
}
int main() {
  if (constructors::run() != 0)
    return 1;
  if (destructors::run() != 0)
    return 2;
  if (conversions::run() != 0)
    return 3;
  if (nested::run() != 0)
    return 4;
  if (partial::run() != 0)
    return 5;
  if (constrained::run() != 0)
    return 6;
  return 0;
}
