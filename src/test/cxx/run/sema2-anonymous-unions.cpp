/* cxx-run-flags: -std=c++20 -fsema2 -fno-rtti */
/* [class.union.anon]: the members of anonymous unions and structs by name:
   members, constructors, default member initializers, aggregates, templates,
   constant evaluation, pointers to members, a namespace's and a block's
   union.  (B::b is a + 1 of the anonymous struct's a: clang 23 reads the
   first member of B when that runs, and folds it as here; GCC 15 gives 4) */
struct S { int s; S() : s(5) { } S(int v) : s(v) { } S(const S &o) : s(o.s + 1) { } ~S() { s = 0; } };
struct A { int k; union { int i; float f; struct { short lo, hi; }; }; int t; };
struct B { int k = 1; union { int i; const char *p = "xy"; }; struct { int a = 3, b = a + 1; }; int c = b; };
struct C { union { int i; double d; }; int tag; C() : i(7), tag(1) { } C(double x) : d(x), tag(2) { } C(char) : tag(3) { d = 9.5; } };
struct D { union { S s; int i; }; bool has; D() : i(0), has(false) { } D(int v) : s(v), has(true) { } ~D() { if (has) has = false; } };
struct E { struct { S s; int i; }; int j; };
struct Outer { int pad; struct In { int q; union { int u; char c[4]; }; } in; };
struct Der : A { int x; int get() { return i + x; } int *at() { return &i; } };
template <class T> struct Opt { union { char none; T value; }; bool engaged; Opt() : none(0), engaged(false) { } Opt(const T &t) : value(t), engaged(true) { } const T &get() const { return value; } int base = 4; ~Opt() { } };
template <class T> struct Nsd { union { T a = T(6); char b; }; struct { T x = T(1); T y; }; };
union U { int i; struct { char c0, c1, c2, c3; }; union { unsigned u; }; };
static union { int g1; char g2; };
constexpr struct K { union { int i; double d; }; constexpr K(int v) : i(v) { } constexpr K(double v) : d(v) { } } k1(4), k2(2.5);
static_assert(k1.i == 4 && k2.d == 2.5);
constexpr B kb{}; static_assert(kb.p[1] == 'y' && kb.b == 4 && kb.c == 4);
constexpr int act() { A a{1, {2}, 3}; a.f = 1.5f; a.i = 8; return a.i + a.k + a.t; } static_assert(act() == 12);
struct P1 { private: union { int z; int w; }; public: int f() { z = 3; return w; } static int P1::*mp() { return &P1::w; } };
int off(int A::*p) { A a{}; a.i = 77; return a.*p; }
int local(int n) { union { int a; char c[4]; }; a = n; c[1] = 1; return a; }
struct T2 { struct { int x; } m; struct { int y; } n; enum { Ea } e; };
template <class X> int size_of(X) { return sizeof(X); }
int main() {
  A a = {1, 2, 3}; if (a.i != 2 || a.t != 3) return 1; a.lo = 5; a.hi = 1; if (a.i != 0x10005) return 2;
  A a2{.k = 4, .f = 1.0f, .t = 9}; if (a2.i != 0x3f800000 || a2.t != 9) return 3;
  A a3{.i = 6}; if (a3.k || a3.i != 6) return 4; A a4 = a2; a4.k++; a3 = a4; if (a3.f != 1.0f || a3.k != 5) return 5;
  B b; if (b.p[0] != 'x' || b.a != 3 || b.b != 4 || b.c != 4 || b.k != 1) return 6;
  B b2{5, {.i = 8}, {1}}; if (b2.i != 8 || b2.b != 2 || b2.c != 2) return 7;
  C c, c1(2.5), c2('a'); if (c.i != 7 || c1.d != 2.5 || c2.d != 9.5 || c2.tag != 3) return 8;
  { D d, d1(4); if (d.has || d1.s.s != 4) return 9; }
  E e; if (e.s.s != 5) return 10; E e1(e); if (e1.s.s != 6) return 11;
  Outer o{1, {2, {3}}}; if (o.in.u != 3 || o.in.c[0] != 3) return 12;
  Der d; d.i = 4; d.x = 5; if (d.get() != 9 || *d.at() != 4) return 13;
  Opt<S> os, ot(S(3)); if (os.engaged || ot.get().s != 4 || ot.base != 4) return 14;
  Nsd<int> ns; if (ns.a != 6 || ns.x != 1) return 15; Nsd<long> nl{{.b = 3}, {2, 4}}; if (nl.b != 3 || nl.y != 4 || nl.x != 2) return 16;
  U u{.c1 = 1}; if (u.u != 256 || u.i != 256) return 17; g1 = 0x4142; if (g2 != 0x42) return 18; if (off(&A::i) != 77) return 19; if (local(0) != 256) return 20;
  P1 p; p.f(); if (p.*P1::mp() != 3) return 21; if (__builtin_offsetof(A, hi) != 6) return 22; int act2 = act(); if (act2 != 12) return 23;
  T2 t{{1}, {2}, T2::Ea}; if (size_of(t.m) + size_of(t.n) + size_of(t.e) != 12) return 24;
  return 0;
}
