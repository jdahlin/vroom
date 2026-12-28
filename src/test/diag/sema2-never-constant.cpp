/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [dcl.constexpr]/6: "if no argument values exist such that an invocation
   of the function or constructor could be an evaluated subexpression of a
   core constant expression ... the program is ill-formed, no diagnostic
   required", which is reported as clang does */
namespace p1
{
int nc();
constexpr int g() { return 0; }
constexpr int a1() { g(); nc(); return 0; }
constexpr int a2() { int (*p)() = &g; p(); nc(); return 0; }
struct S { int (*p)() = &g; int (*q[1])() = {&g}; int k = 1; };
constexpr int a3() { S s{}; s.p(); nc(); return 0; }
constexpr int a4() { S s{}; s.k; nc(); return 0; }
constexpr int a5() { S s{}; nc(); return 0; }
constexpr int a6() { S s; int x = s.k; nc(); return 0; }
constexpr int a7() { S s{}; int x = s.k; nc(); return 0; }
constexpr int a8() { S s{}; (s.q[1])(); return 0; }
constexpr int a9() { S s{}; (s.q[0])(); nc(); return 0; }
constexpr int b1() { S s = {&g}; s.p(); nc(); return 0; }
constexpr int b2(int n) { return n + nc(); }
constexpr int b3(int n) { int x = n; nc(); return x; }
constexpr int b4(int n) { n = 1; nc(); return n; }
constexpr int b5(int n) { if (n) return 1; nc(); return n; }
constexpr int b6(int n) { return n ? nc() : nc(); }
constexpr int b7(int n) { return g2(n, nc()); }
constexpr int g3(int, int) { return 1; }
constexpr int b8(int n) { return g3(n, nc()); }
constexpr int b9(int n) { int a[2] = {n, nc()}; return 1; }
constexpr int c1(int n) { return n && nc(); }
constexpr int c2(int n) { return nc() && n; }
constexpr int c3(int n) { n; nc(); return 1; }
constexpr int c4(int n) { n + 1; nc(); return 1; }
constexpr int c5(int n) { int x = 0; x = n; nc(); return 1; }
constexpr int c6(int n) { return -n + 1/0; }
struct T { int k; constexpr int f() { k = 1; nc(); return k; } constexpr int f2() const { return k + nc(); } constexpr int f3() const { int j = k; nc(); return 1; } constexpr T(int a) : k(a) { nc(); } };
constexpr int c7(int n) { while (n) nc(); nc(); return 1; }
constexpr int c8(int n) { for (int i = 0; i < 2; i++) { int q = n; nc(); } return 1; }
constexpr int c9(int n) { int *p = &n; *p; nc(); return 1; }
constexpr int d1(int n) { switch (n) { case 1: return 1; } nc(); return 1; }
constexpr int d2(int *n) { int &r = *n; nc(); return 1; }
constexpr int d3(int n) { return (n, nc()); }
constexpr int d4(int n) { int y = n; int z = y; return nc(); }
} // namespace p1
namespace p2
{
namespace std { template<class E> struct initializer_list { const E*first; __SIZE_TYPE__ n; const E *begin() const {return first;} const E*end() const {return first+n;} }; }
struct L { int k; int bg() const; constexpr int cg() const { return k; } static int s(int); };
int nc(int); int nc0();
constexpr int f1(L l) { l.bg(); return 1; }
constexpr int f2(L l) { return l.bg(); }
constexpr int f3(const L &l) { return l.bg(); }
constexpr int f4(L l) { int x = l.bg(); return x; }
constexpr int f5(std::initializer_list<int> l) { for (int i : l) return i; return 1; }
constexpr int f6(std::initializer_list<int> l) { return *l.begin(); }
struct C { int b = 0; constexpr C(std::initializer_list<int> l) { for (int i : l) b = i; } };
struct B { int b = 0; }; struct C2 : B { constexpr C2(std::initializer_list<int> l) { for (int i : l) b = i; } };
constexpr int g1(int n) { return nc(n); }
constexpr int g2(int n) { nc(n); nc0(); return 1; }
constexpr int g3(int n) { throw n; }
constexpr int g4(int n) { throw 1; }
constexpr int g5() { throw 1; }
constexpr int g6(int n) { L l(n); return nc0(); }
constexpr int g7(const char *p) { return *reinterpret_cast<const int*>(p); }
constexpr const int* g8(const void *p) { return static_cast<const int*>(p); }
constexpr const int* g9() { int a = 1; const void *p = &a; return static_cast<const int*>(p); }
extern int glob;
constexpr int h1(int n) { glob = n; return 1; }
constexpr int h2(int n) { glob = 1; return 1; }
constexpr int h3(int n) { return glob; }
constexpr int h4(int n) { glob++; return n; }
constexpr int h5(int n) { return n + glob; }
constexpr int h6(int n) { return L::s(n); }
constexpr int h7(int n) { if (n) nc0(); return 1; }
constexpr int h8(int n) { delete (int *)0; asm(""); return 1; }
constexpr int h9(bool b) { return b ? nc0() : 1; }
} // namespace p2
namespace p3
{
namespace std { template<class E> struct initializer_list { const E*first; __SIZE_TYPE__ n; const E *begin() const {return first;} const E*end() const {return first+n;} }; }
struct L { int k; int bg() const; };
int nc(int); int nc0(); void sink(int);
struct A1 { int b = 0; constexpr A1(int n) { nc0(); } };
struct A2 { int b = 0; constexpr A2(int n) { nc(n); } };
struct A3 { int b = 0; constexpr A3(L l) { l.bg(); } };
struct A4 { int b = 0; constexpr A4(L l) { int x = l.bg(); } };
struct A5 { int b = 0; constexpr A5(L l) { b = l.bg(); } };
struct A6 { int b = 0; constexpr A6(int n) { for (;;) { nc0(); } } };
struct A7 { int b = 0; constexpr A7(int n) { int x = nc0(); } };
struct A8 { int b = 0; constexpr A8() { nc0(); } };
struct A9 { constexpr A9(L l) { l.bg(); } };
constexpr void v1(L l) { for (int i = l.bg();;) {} }
constexpr void v2(L l) { auto &&r = l; r.bg(); }
constexpr void v3(L l) { L &r = l; int k = r.bg(); }
constexpr void v4(std::initializer_list<int> l) { for (int i : l) ; }
constexpr int v5(std::initializer_list<int> l) { for (int i : l) ; return 1; }
constexpr int v6(std::initializer_list<int> l) { int b = 0; for (int i : l) b = i; return 1; }
constexpr int v7(std::initializer_list<int> l) { int b = 0; for (int i : l) b |= 1; return 1; }
struct A0 { constexpr A0(std::initializer_list<int> l) { for (int i : l) ; } };
constexpr int v8(int n) { return L{n}.bg(); }
constexpr int v9(int n) { return static_cast<const int*>((const void*)0) ? 1 : n; }
} // namespace p3
