/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: statement expressions, local labels and computed gotos clang
   rejects */
int g = ({ 1; });
void a(int x) { if (x) goto in; ({ in:; 3; }); }
void b(int x) { switch (x) { ({ case 1:; 3; }); } }
struct S { ~S(); };
void c(int x) { void *p = &&l; { S s; goto *p; } l:; }
void d(int x) { goto *x; }
void e() { void *p = &&nope; }
int f(int x) { __label__ q; { __label__ q; q:; goto q; } goto q; q: return 1; }
void h() { __label__ q; }
static_assert(noexcept(({ 1; })));
int t(); static_assert(!noexcept(({ t(); })));
constexpr int k(int a) { int s = 0; for (;;) { s = ({ if (a) break; 3; }); return s; } return 9; }
static_assert(k(1) == 9);
constexpr int k2(int a) { goto l; l: return 1; }
void vv() { int x = ({ ; }); }
