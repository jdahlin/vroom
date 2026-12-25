/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T5: lvalue and rvalue references ([dcl.ref]), bound directly
   ([dcl.init.ref]/5.1); accepted, as clang does */
int x = 1;
const int cx = 2;
int &a = x;
extern int &a;
const int &b = x;              /* [dcl.init.ref]/4: reference-compatible */
const int &c = cx;
typedef int &L;
typedef int &&R;
L &d = x;                      /* [dcl.ref]/6: int & */
extern int &d;
L &&e = x;                     /* int & */
extern int &e;
R &f = x;                      /* int & */
extern int &f;
R g();
extern int &&g();              /* R names int && */
const L h = x;                 /* [dcl.ref]/1: the const is ignored */
extern int &h;
extern int &i;                 /* [dcl.ref]/5: extern needs no initializer */
int &j();
int &k = j();                  /* a call of j is an lvalue */
int &l = a;                    /* a names the object a refers to */
int &(m) = x;
int &&n();
