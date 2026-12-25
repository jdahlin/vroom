/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T13: & and *, on clang's lines */
int x;
int *p = &x;
void *vp = p;
int a[3];
const int cx = 2;
int *b1 = &1;                  /* [expr.unary.op]/3: an rvalue */
int b2 = *x;                   /* /1: not a pointer */
int b3 = *vp;                  /* /1: void is no object type */
int b4 = *nullptr;
long *b5 = &x;                 /* [conv] */
int *b6 = &cx;                 /* [conv.qual]: const dropped */
long *b7 = a;
int (*b8)[3] = a;
int g(int);
long (*b9)(int) = g;
void *b10 = g;                 /* a function is no object */
int *b11 = &g;
