/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
/* [impl.clang] __builtin_is_within_lifetime, a consteval function: P2641R4
   std::is_within_lifetime. The lines without an error are constant. */
#define W __builtin_is_within_lifetime
struct A { int a = 1; bool b = W(&a); constexpr A() {} };
constexpr bool f() { A x; return x.b; }
constexpr bool f1 = f();
struct B { int a = 1; bool b = false; constexpr B() { b = W(&a); } };
consteval bool g() { B x; return x.b; }
constexpr bool g1 = g();
struct C { bool b = false; constexpr C() { b = W(this); } };
consteval bool h() { C x; return x.b; }
constexpr bool h1 = h();
struct D { bool *p; int k = 0; constexpr D(bool *q) : p(q) {} constexpr ~D() { *p = W(&k); } };
consteval bool i() { bool r = false; { D x(&r); } return r; }
constexpr bool i1 = i();
consteval bool k() { A *p = new A; bool r = p->b; delete p; return r; }
constexpr bool k1 = k();
int nc; constexpr bool l1 = W(&nc);
extern const int ec; constexpr bool l2 = W(&ec);
const int c3 = 3; constexpr bool l3 = W(&c3);
int fn(); constexpr bool l4 = W(&fn);
consteval bool m(const int *p) { return W(p); }
constexpr bool l5 = W("abc"); constexpr bool l6 = m(&nc);
struct S { int x, y; };
consteval int rd() { S s{1, 2}; int *p = &s.x; using T = int; p->~T(); return s.x; }
constexpr int l7 = rd();
struct E { int e = 0; constexpr ~E() {} };
consteval bool ed() { E e; e.~E(); bool r = W(&e) || W(&e.e); new (&e) E; return r; }
consteval bool q() { S s{1, 2}; int *p = &s.x; using T = int; p->~T(); if (W(p)) throw 1; s.x = 4; if (W(p)) return true; return false; }
constexpr bool l9 = q();
bool rt(int *p) { return W(p); }
constexpr bool rc(int *p) { return W(p); }
template<class T> constexpr bool rt2(T *p) { return W(p); }
constexpr int g8 = 1; static_assert(rt2(&g8)); bool g9 = rt2(&nc);
auto pf = &__builtin_is_within_lifetime;
struct In; extern In in; constexpr bool l10 = W(&in);
struct D2 { bool *p; int k = 0; constexpr D2(bool *q) : p(q) {} constexpr ~D2() { if consteval { *p = __builtin_is_within_lifetime(&k); } } };
consteval bool i2() { bool r = false; { D2 x(&r); } return r; }
static_assert(i2());
struct C2 { bool b = false; int m = 1; constexpr C2() { if consteval { b = __builtin_is_within_lifetime(&m); } } };
consteval bool h1b() { C2 x; return x.b; }
static_assert(h1b());
struct O { int z = 1; C2 c; };
consteval bool h2() { O x; return x.c.b; }
static_assert(h2());
struct P { bool b = false; constexpr P(int *p) { if consteval { b = __builtin_is_within_lifetime(p); } } };
struct Q { int z = 1; P c; constexpr Q() : c(&z) {} };
consteval bool h3() { Q x; return x.c.b; }
static_assert(h3());
struct R { int z = 1; P c = &z; };
consteval bool h4() { R x{}; return x.c.b; }
static_assert(h4());
consteval bool h5() { int a[2] = {1, __builtin_is_within_lifetime(&a[0])}; return a[1]; }
static_assert(h5());
constexpr R r6 = {}; 
constexpr bool b7 = [] { int q = 3; P p(&q); return p.b; }();
static_assert(b7);
consteval bool h8() { int *p = new int(3); bool r = __builtin_is_within_lifetime(p); delete p; return r; }
static_assert(h8());
consteval bool h9() { C2 *p = new C2; bool r = p->b; delete p; return r; }
static_assert(h9());
