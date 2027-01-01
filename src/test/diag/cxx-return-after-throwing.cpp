/* [impl.clang] -Wreturn-type: a call of a function that does nothing but throw ends its path, as clang infers; not of a virtual one, of a specialization, of one defined later or of one that does more, and it says nothing of a noreturn function or of what is uninitialized */
/* diag-vxx-flags: -std=c++20 -Wsometimes-uninitialized */
void die() { throw 1; }
struct S { void member() { throw 1; } static void alone() { throw; } virtual void overridden() { throw 1; } };
template <class T> struct G { static void member() { throw 1; } };
template <class T> void specialized(T x) { throw x; }
auto lambda = [] { throw 1; };
void more() { int x = 1; throw x; }
void sometimes(int c) { if (c) throw 1; }
void later();
int a() { die(); }
int b(int c) { if (c) return 1; die(); }
int c(S &s) { s.member(); }
int d() { S::alone(); }
int e() { G<int>::member(); }
int f() { lambda(); }
/* (clang warns of this one) */ int g(int c) { switch (c) { case 1: return 1; default: die(); } }
int h(S &s) { s.overridden(); }
int i() { specialized(1); }
int j() { more(); }
int k(int c) { sometimes(c); }
int l() { later(); }
int m(int c) { if (c > 2) return 1; if (c) die(); }
void later() { throw 1; }
[[noreturn]] void n() { die(); }
int o(int c) { int x; if (c) x = 1; else die(); return x; }
