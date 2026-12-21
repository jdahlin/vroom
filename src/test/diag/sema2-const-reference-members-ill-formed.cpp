/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.default.ctor]/2.3, /2.4, [class.copy.assign]/7.2, /7.3 and
   [dcl.init]/7: const and reference members, as clang reports them */
struct R { int &r; };
struct C { const int c; };
struct Ok { const int c = 1; int &r; };
void f(int &x) { R a; }
void g() { C b; }
void h(int &x) { R ra{x}, rb{x}; ra = rb; }
void i() { C ca{1}, cb{2}; ca = cb; }
struct S { int x; };
void j() { const S s; }
struct T { int x = 1; }; const T t;
struct U { U() {} }; const U u;
struct V { int y; }; void k() { const V v[2]; }
void l() { const int n; }
