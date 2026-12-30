/* [dcl.struct.bind]: arrays, tuple-like classes and data members bound, by
   value and by reference, in templates and constant evaluation */
typedef decltype(sizeof 0) size_t;
namespace std { template <class T> struct tuple_size; template <size_t I, class T> struct tuple_element;
 }
struct P { int a; double b; char c; };
struct Base { int x, y; }; struct Der : Base {};
struct R { int &r; const int k; mutable int m; };
struct C { int n; C(int n) : n(n) {} C(const C &o) : n(o.n + 1) {} ~C() {} };
namespace N { struct T { int a = 1; long b = 2; }; template <size_t I> auto &get(T &t) { if constexpr (I == 0) return t.a; else return t.b; }
 template <size_t I> auto get(T &&t) { if constexpr (I == 0) return t.a + 10; else return t.b + 10; } }
namespace std { template <> struct tuple_size<N::T> { static constexpr size_t value = 2; }; }
namespace std { template <> struct tuple_element<0, N::T> { using type = int; }; }
namespace std { template <> struct tuple_element<1, N::T> { using type = long; }; }
template <class A, class B> struct is_same { static constexpr bool value = false; };
template <class A> struct is_same<A, A> { static constexpr bool value = true; };
P gp{1, 2.0, 'c'};
auto [ga, gb, gc] = gp;
static auto &[ra, rb, rc] = gp;
namespace Q { auto [qa, qb] = Base{3, 4}; int arr[2] = {5, 6}; auto &[u, v] = arr; }
template <class T> int f(T t) { auto [a, b] = t; auto &[c, d] = t; c = 5; const auto &[e, g] = t; return a + b + e * 100; }
constexpr int cf() { Base b{3, 4}; auto [x, y] = b; x += 10; auto &[p, q] = b; p = 1; return x * 10 + y + p + b.x; }
static_assert(cf() == 136);
int once = 0;
P mk() { once++; return {4, 5.0, 'z'}; }
int main() {
  auto [a, b, c] = mk(); a++; if (a != 5 || b != 5.0 || c != 'z' || once != 1) return 1;
  auto &[x, y, z] = gp; x = 42; if (gp.a != 42 || ga != 1 || ra != 42 || &rb != &gp.b || gc != 'c') return 2;
  static_assert(is_same<decltype(a), int>::value && is_same<decltype((a)), int &>::value);
  const auto [ca, cb, cc] = gp; static_assert(is_same<decltype(ca), const int>::value);
  Der d; d.x = 1; d.y = 2; auto [dx, dy] = d; if (dx + dy != 3) return 3;
  int i = 9; R r{i, 5, 6}; const auto &[rr, rk, rm] = r; rr = 10; rm = 8; if (i != 10 || r.m != 8 || rk != 5) return 4;
  static_assert(is_same<decltype(rr), int &>::value);
  int ar[3] = {1, 2, 3}; auto [a0, a1, a2] = ar; a0 = 50; if (ar[0] != 1 || a0 + a1 + a2 != 55) return 5;
  auto &[b0, b1, b2] = ar; b0 = 50; if (ar[0] != 50) return 6;
  C cs[2] = {1, 2}; auto [c0, c1] = cs; if (c0.n != 2 || c1.n != 3) return 7;
  N::T t; auto &[ta, tb] = t; ta = 11; if (t.a != 11 || tb != 2) return 8;
  auto [tc, td] = t; if (tc != 21 || td != 12) return 9;
  static_assert(is_same<decltype(tc), int>::value);
  if (f(Base{1, 2}) != 503 || Q::qa != 3 || Q::v != 6) return 11;
  return 0;
}
