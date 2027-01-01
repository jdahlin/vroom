/* -Wuninitialized, -Wsometimes-uninitialized and -Wconditional-uninitialized over the flow of a C++ body */
/* diag-vxx-flags: -std=c++23 -Wall -Wconditional-uninitialized -Wno-unused */
void cr(const int &); void rr(int &); void cp(const int *); struct S { S(const int &); int m; int get() const; };
int a() { int x; cr(x); return x; }
int b() { int x; rr(x); return x; }
int c() { int x; cp(&x); return 0; }
int d() { int x; S s(x); return 0; }
int e() { int x; auto l = [x] { return x; }; return l(); }
int f() { int x; auto l = [&x] { return x; }; return l(); }
int g() { int x; x; (void)x; static_cast<void>(x); return x; }
int h() { int x; const int &r = x; return r; }
int i(int c) { int x; int q[2] = {1, 2}; for (int v : q) x = v; return x; }
int j(int c) { int x; try { if (c) throw 1; x = 1; } catch (...) { return x; } return x; }
int k(int c) { int x{}; int y; int &z = y; return x + z; }
int l(int c) { int x; if (c) throw 1; else x = 1; return x; }
int m(int c) { if (c) throw 1; }
int n(int c) { try { return 1; } catch (...) { } }
int o(int c) { if constexpr (sizeof(int) == 4) return 1; }
int p(int c) { while (true) { } }
auto q = [](int c) -> int { if (c) return 1; };
struct T { [[noreturn]] ~T(); }; int r() { T t; }
[[noreturn]] void s(int c) { if (c) throw 1; }
template <class U> U t(U c) { if (c) return 1; } template int t(int);
int u(int c) { int x; if (int y = c) x = y; return x; }
int v(int *p) { int x; x += *p; return x; }
int w() { int x = x + 1; int y = y; return x + y; }
int main() { }
int y1() { int x; cr(x); return 0; }
int y2(bool b) { int x; return b ? x : 0; }
struct C { int a; C() { int z; a = z; } ~C() { int z; a += z; } };
int y3(int c) { int x; if (!(c && (x = c))) return 1; return x; }
enum class E { A, B }; int y4(E e) { switch (e) { case E::A: return 1; case E::B: return 2; } }
int y5(E e) { switch (e) { case E::A: return 1; } }
int y6() { int *p; *p = 1; return 0; } int y7() { int x; int *p = &x; return x; }
int y8(int c) { try { return c; } catch (int) { return 2; } }
template <class U> int y9(U c) { if (c) return 1; }
struct V { virtual ~V(); int f(int c) { int x; if (c) x = 1; return x; } };
const int &z1() { int a; return a; }
int z2(int c) { __builtin_unreachable(); } int z3(int c) { __builtin_trap(); }
int z4(int c) { do { if (c) return 1; } while (false); }
int z5(int c) { int x; while (c--) { int y; if (c) y = x; x = y; } return x; }
