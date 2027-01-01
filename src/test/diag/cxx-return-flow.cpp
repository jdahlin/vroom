/* -Wreturn-type and -Winvalid-noreturn: how a body can end */
/* diag-vxx-flags: -std=c++23 -Wall -Wno-unused */
void cr(const int &); void cp(const int *); int g(int); void cpp2(const int *const *);
int a(int c) { int x; try { g(c); x = 1; } catch (...) { } return x; }
int b(int c) { int x; try { g(c); x = 1; } catch (...) { g(1); } return x; }
int d(int c) { int x; x = 1; try { g(c); } catch (...) { return x; } return 0; }
int e(int c) { int x; try { x = 1; g(c); } catch (int) { return x; } catch (...) { return 2; } return x; }
void f(int c) { int x; if (c) x = 1; cr(x); }
void h() { int x; cr(x); cp(&x); }
void h2() { int x; cp(&x); cr(x); int y = x; }
void h3() { int x[3]; cp(x); int *p; cp(p); int *q; cpp2(&q); }
int i(int c) { int q[2] = {1,2}; int x; for (int v : q) x = v; return x; }
struct M { void m(const int &); M &operator<<(const int &); static void s(const int *); };
void j(M m) { int x; m.m(x); int y; m << y; int z; M::s(&z); }
void k(int c) { int x; while (c) { cr(x); x = 1; } }
int l(int c) { int x; do { g(x); x = 1; } while (c); return 0; }
int m(int c) { int x; switch (c) { default: g(x); } return 0; }
int n(int c) { for (;;) { int x; if (c) break; g(x); x = 1; } return 0; }
namespace vectors {
typedef float F __attribute__((ext_vector_type(4))); typedef float G __attribute__((vector_size(16)));
float a() { F v; return v[0]; }
float b() { F v; return v.x; }
float c() { G v; return v[0]; }
F d() { F v; v.x = 1; return v; }
F e() { F v; v[1] = 1; return v; }
G f() { G v; return v; }
F g() { F v; return v.yxxx; }
bool need(const char *, const int **); struct I { int v; };
int h(int c) { const int *o; if (c && need("a", &o)) return *o; return 0; }
int i(int c) { const int *o; int r = 0; if (c < 5 && need("a", &o)) { r = *o; } return r; }
int j(int c) { const int *o; int r = 0; if (c < 5 && need("a", &o)) { static constexpr int k = 3; r = *o; } return r; }
int k(int c) { const int *o; int r = 0; if (c < 5 && need("a", &o)) { static I q = I{r}; r = *o; } return r; }
}
