/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: the jumps [stmt.dcl]/3 and [stmt.if]/2 do not allow, labels
   ([stmt.label]), case ranges and the ranges of [stmt.ranged] */
struct S { S(); ~S(); };
void a(int x) { switch (x) { case 1: S s; case 2:; } }
void b(int x) { if (x) goto l; int y = 1; l:; }
void b2(int x) { if (x) goto l; S s; l:; }
void c() { goto nope; }
void d() { l:; l:; }
void e(int x) { switch (x) { case 1 ... 5:; case 3:; case 9 ... 7:; } }
template <bool B> void f() { if constexpr (B) { l:; } goto l; }
template <int A, int B> void g(int x) { switch (x) { case A:; case B:; } }
template void g<1, 1>(int);
void h(int x) { if constexpr (true) { case 1:; } switch (x) { if constexpr (true) { case 2:; } } }
enum class E { A }; enum class F { A };
void i(E e) { switch (e) { case F::A:; case 0:; } }
void j(double d) { switch (d) {} }
void l(int *n) { for (int x : n); }
extern int un[]; void m() { for (int x : un); }
void n() { unused: ; }
void o() { switch (1) { case 1000000000000: ; } }
