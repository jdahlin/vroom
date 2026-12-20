/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T10: typedef-names of compound types and alias-declarations
   ([dcl.typedef]); accepted, as clang does */
typedef int F(int);                /* [dcl.fct]/12: a function type */
F f;                               /* declares int f(int) */
int f(int);
F *pf;
extern int (*pf)(int);
void m(F);                         /* [dcl.fct]/5: adjusted */
void m(int (*)(int));
typedef int T, *TP, TA[2];
TP tp;
extern int *tp;
TA ta;
extern int ta[2];
typedef int T;
using P = const int *;             /* [dcl.typedef]/2 */
P p;
extern const int *p;
using A = int[3];
A a;
extern int a[3];
using G = int (int, ...);
G g;
int g(int, ...);
using U = int;
using U = int;
using U = T;
const F cf;                        /* [dcl.fct]/9: the const ignored */
const F *pcf;
extern F *pcf;
int block()
{
    using L = int;
    L l = 2;
    return l;
}
