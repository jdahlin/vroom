/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.copy.ctor]/15, [class.copy.assign]/13: the implicit copy members of
   a union copy its object representation; default member initializers of
   variant members; constructors of anonymous structs in unions */
int log_ = 0;
struct S { int s; S() : s(5) { log_ += 1; } S(const S &o) : s(o.s) { log_ += 10; } S &operator=(const S &o) { s = o.s; log_ += 100; return *this; } ~S() { log_ += 1000; } };
union U { int a; char c[6]; double d; };
struct H { U u; int k; };
union V { S s; int i; V() : i(1) { } V(const V &o) : i(o.i) { } ~V() { } };
struct W { struct { S s; }; int j = 2; };
struct Q { union { struct { int a, b; }; struct { char c = 'c'; int d = 4; }; }; };
struct R { union { struct { int a, b; }; int z; }; R() : a(1), b(2) { } R(int q) : z(q) { } };
struct M { const int k; union { int i = 3; float f; }; M() : k(1) { } M(int v) : k(v), f(2.0f) { } };
template <class T, class E> struct Ex { bool has; union { T v; E e; }; constexpr Ex(T t) : has(true), v(t) { } constexpr Ex(E x, int) : has(false), e(x) { } constexpr T get() const { return has ? v : T(); } };
constexpr Ex<int, char> e1(5); static_assert(e1.get() == 5 && e1.has); constexpr Ex<int, char> e2('x', 1); static_assert(e2.e == 'x');
union Big { int a[40]; char c; };
Big pass(Big b) { b.a[39]++; return b; }
constexpr int cu() { U a{3}; U b = a; U c{4}; c = b; return c.a; } static_assert(cu() == 3);
constexpr int cu2() { H a{{3}, 1}; H b(a); b.u.a = 6; a = b; return a.u.a; } static_assert(cu2() == 6);
/* defaulted after their declaration: definitions of their own */
union X { int a; double d; X(int v) : a(v) { } X(const X &); X(X &&); X &operator=(const X &); X &operator=(X &&); };
X::X(const X &) = default; X::X(X &&) = default; X &X::operator=(const X &) = default; X &X::operator=(X &&) = default;
/* a member copied by its constructor beside an anonymous union's bytes */
struct Y { S s; union { int i; double d; }; struct { S t; int k; }; };
int main() {
  U a; a.d = 2.5; U b(a); if (b.d != 2.5) return 1; U c; c = b; if (c.d != 2.5) return 2; (c = a).a = 4; if (c.a != 4) return 3;
  H h{{7}, 1}, g(h); g.k = 2; h = g; if (h.u.a != 7 || h.k != 2) return 4;
  { W w; W x(w); x = w; if (x.s.s != 5 || log_ != 111) return 5; } if (log_ != 2111) return 6;
  Q q; if (q.c != 'c' || q.d != 4) return 7; R r, r1(8); if (r.a != 1 || r.b != 2 || r1.z != 8) return 8;
  M m, m1(9); if (m.i != 3 || m1.f != 2.0f || m1.k != 9) return 9;
  Big p{{1}}; p.a[39] = 4; Big y = pass(p); if (y.a[39] != 5 || y.a[0] != 1 || p.a[39] != 4) return 10;
  V v; V v2(v); if (v2.i != 1) return 11;
  U ua[2] = {{1}, {2}}; H hh{{3}, 4}, *hp = &hh; U *up = &hp->u; *up = ua[1]; if (hp->u.a != 2 || hp->k != 4) return 12;
  X x(5), x2(x), x3(X(7)); X &xr = x2; X x4(x3); if (xr.a != 5 || x4.a != 7) return 16; x.d = 1.5; (x2 = x3 = x).a++; x2.d = x.d; if (x3.d != 1.5 || x2.d != 1.5) return 13;
  log_ = 0; Y w1; w1.d = 4.5; w1.k = 6; Y w2(w1); if (log_ != 22 || w2.d != 4.5 || w2.k != 6 || w2.t.s != 5) return 14; w1.d = 8; w1.k = 1; w2 = w1; if (log_ != 222 || w2.d != 8 || w2.k != 1) return 15;
  return 0;
}
