/* diag-flags: -x c++ -std=c++98 */
/* diag-differs: vcc reports at the declaration and cites [except.spec] */
void f() throw(int);
void g() throw();
void (*p)() throw() = &f;
void (*q)() throw(int) = g;
struct A { void m() throw(int); };
void (A::*pm)() throw() = &A::m;
void h() { q = f; p = f; }
