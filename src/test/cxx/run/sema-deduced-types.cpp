/* [dcl.spec.auto]: types deduced from initializers and return statements, of
   functions, members, templates and their instantiations */
extern "C" int puts(const char *);
struct A { int n; A(int x) : n(x) {} A(const A &o) : n(o.n + 100) {} ~A() {} };
auto make(int x) { A a(x); return a; }
decltype(auto) mk2(int x) { return A(x); }
auto later();
auto later() { return 5L; }
struct B { static auto k(int x) { return x ? 1 : 2; } friend auto fr(B) { return 3; } auto operator+(int x) const { return x + 1; } int v[2] = {1, 2}; auto &at(int i) { return v[i]; } };
template <class T> struct Base { T v; auto &get() { return v; } const auto &cget() const { return v; } };
struct D : Base<int> { auto twice() { return get() * 2; } };
template <class T> auto rec(T n) { if (n == 0) return n; return rec(n - 1) + n; }
template <class T> auto arrow(T t) -> decltype(auto) { return t; }
template <class T> struct Holder { static inline auto count = T(4); static const auto k = 3; T t; auto sum(T u) { auto &self = *this; const auto x = self.t + u; return x; } };
auto str() { return "abc"; }
auto fnp() { return &str; }
auto *pp() { return "xyz"; }
int cnt = 0;
auto v() { cnt++; return; }
constexpr auto sq(int x) { return x * x; }
int ar[sq(3)];
int main() {
  if (make(1).n != 1 || mk2(2).n != 2 || later() != 5) return 1;
  B b; if (B::k(1) != 1 || fr(b) != 3 || b + 4 != 5 || (b.at(1) = 7, b.v[1]) != 7) return 2;
  D d; d.get() = 21; if (d.twice() != 42 || d.cget() != 21) return 3;
  if (rec(4) != 10 || arrow(3) != 3) return 4;
  Holder<int> h{5}; if (Holder<int>::count != 4 || h.sum(2) != 7 || Holder<int>::k != 3) return 5;
  if (str()[1] != 'b' || fnp()()[2] != 'c' || pp()[0] != 'x') return 6;
  v(); if (cnt != 1 || sizeof(ar) != 36) return 7;
  const auto &t = make(9); auto &&u = make(10); if (t.n != 9 || u.n != 10) return 8;
  auto i = 1, *j = &i; if (*j != 1) return 9;
  for (auto q = 0, e = 3; q < e; q++) cnt++;
  if (cnt != 4) return 10;
  static auto st = 3; st++; if (st != 4) return 11;
  if (auto w = b.v[0]; w != 1) return 12;
  return 0;
}
