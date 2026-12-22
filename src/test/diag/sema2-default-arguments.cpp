/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.fct.default]: ill-formed default arguments and calls, on clang's
   lines */
void a(int x = 1, int y);
void b(int x, int y = 1);
void b(int x, int y = 1);
enum E { e1 };
void c(E m = e1 | e1);
void d(int x, int y = 2);
struct S { void m(int x, int y = 2); };
void use(S s) {
    d();
    d(1, 2, 3);
    s.m();
    s.m(1, 2, 3);
}
