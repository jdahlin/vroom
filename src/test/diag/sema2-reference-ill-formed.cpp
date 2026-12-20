/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T5: references the standard forbids, on clang's lines */
int x = 1;
const int cx = 2;
int &*a;                       /* [dcl.ref]/5: no pointer to a reference */
void &b = x;                   /* [dcl.ref]/1: no reference to void */
int &c;                        /* [dcl.ref]/5: an initializer is needed */
int &d = cx;                   /* [dcl.init.ref]/5.2: drops const */
int &e = 1;                    /* 5.2: a temporary */
int &&f = x;                   /* 5.4.4: an rvalue reference, an lvalue */
volatile const int &g = 1;     /* 5.2: volatile */
typedef int &L;
L *h;                          /* [dcl.ref]/5 through a typedef */
int &i = x;
extern int &&i;                /* [dcl.ref]/2: distinct types */
int &j = x;
extern const int &j;
int &k();
constexpr int l = k();         /* [expr.const]/5.2: no constant */
