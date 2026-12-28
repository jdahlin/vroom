/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* uses of the members of anonymous unions: access, `this`, designators,
   structured bindings */
struct A { struct { int a; union { int b = a; }; }; };
struct B { union { int c; struct { int d = c; }; }; };
struct C { int e; struct { int f = this->e; int g = sizeof(e); }; };
struct D { static int s; void m(); int h; struct { int i = s; int j = (m(), 1); }; };
struct F { int e; struct { int *p = &e; int F::*q = &F::e; }; int t = p != nullptr; };
struct G { struct { int f = this->f2; int f2; }; };
struct R { int e; union { int a; float f; }; }; 
void f() { auto [x, y] = R{}; }
class P { union { int a; float f; }; public: union { int b; }; protected: struct { int c; }; };
void f1(P &p) { p.a = 1; }
void f2(P &p) { p.b = 1; p.c = 2; }
int P::*f3() { return &P::b; }
int P::*f4() { return &P::a; }
struct Q { const union { int a; }; const struct { int m; }; union { const int k; int z; }; Q() : k(1) { } };
void f5(Q &q) { q.a = 1; }
void f6(Q &q) { q.k = 1; }
void f7(const Q &q) { q.z = 1; }
struct Rr { union { int a; float f; }; int t; };
Rr r1 = {.a = 1, .f = 2.0f};
Rr r2 = {.t = 1, .a = 2};
Rr r4 = {1, 2, 3};
struct S : Rr { int a; }; int f8(S &s) { return s.a + s.f; }
struct T1 { union { int a; }; }; struct T2 { union { int a; }; }; struct T3 : T1, T2 { }; int f9(T3 &t) { return t.a; }
void f10() { int x = a; }
struct N { union { int i; }; N() noexcept(noexcept(i)) : i(0) { } static int g() { return i; } };
constexpr int bad() { Rr r{}; r.f = 1.0f; return r.a; } static_assert(bad() == 0);
template <class T> struct V { union { T a; int a2; }; T &g() { return a; } int h() { return nothere; } };
V<int &> v1;
template <class T> struct W { union { T a; int T_; }; }; W<int> w1; void f11() { w1.a = 1; w1.b = 2; }
struct X { int m; union { int m2; int X; }; };
enum { En }; static union { int En2; int En; };
struct BB { union { int i = 1; int j = 2; }; };
struct CC { union { int i = 1; struct { int j; int k = 2; }; }; };
auto [s1, s2] = Rr{};
void f12() { union { int q; }; q = 1; { int q = 2; } int *p = &q; goto L; union { int late; }; L:; }
int f13() { union { int q = 3; char c; }; return q; }
void f14() { return; union { int &r; }; }
