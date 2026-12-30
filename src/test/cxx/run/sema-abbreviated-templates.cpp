//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
// [dcl.fct]/18: abbreviated function templates: of a namespace, of a class,
// outside it, beside a written template-head, constrained and declared again
template <class T> concept C = sizeof(T) >= 4;
int f(auto x) { return x; }
int g(C auto x, auto... y) { return x + sizeof...(y); }
template <class T> int h(T a, auto b) { return a + b; }
template <class T> struct S { T v; int m(auto x) { return v + x; } int o(auto x); template<class U> int p(U, auto); S(auto a, int) : v(a) {} S() : v() {} auto operator+(auto x) const { return v + x; } };
template <class T> int S<T>::o(auto x) { return v - x; }
template <class T> template <class U> int S<T>::p(U u, auto x) { return v - x - u; }
struct P { int q(auto); static int r(auto &&x) { return x; } friend int fr(P, auto x) { return x; } };
int P::q(auto x) { return x + 1; }
int d(auto); template <class T> int d(T) { return 3; }
auto l(auto x) -> decltype(x) { return x; }
template<class T> int cc(T) requires C<T> { return 1; }
int cc(C auto x) requires (sizeof(x) == 8) { return 2; }
int ptr(auto *p) { return *p; }
namespace N { int z(auto); }
int N::z(auto x) { return x; }
int main() {
  S<int> s(1.5, 1); S<int> t; t.v = 10; int i = 4;
  if (f(1) != 1 || g(1, 2, 3) != 3 || h(1, 2L) != 3) return 1;
  if (s.m(2) != 3 || t.o(3) != 7 || t.p(1L, 2) != 7 || t + 1 != 11) return 2;
  if (P().q(3) != 4 || P::r(5) != 5 || fr(P(), 6) != 6) return 3;
  if (d(1) != 3 || l(4) != 4 || cc(1) != 1 || cc(1L) != 2 || ptr(&i) != 4 || N::z(3) != 3) return 4;
  return 0;
}
