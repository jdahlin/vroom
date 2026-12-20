/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: conversions the model does not have yet */
long double l1;
double d1 = l1;                /* [conv.double]: long double to double */
int i1 = l1;                   /* [conv.fpint] of a long double */
long double l2 = 1.5L;         /* [lex.fcon]: a long double literal */
char nc = 3;
const int k2 = nc;             /* a promotion of no constant */
int a2[k2];                    /* [ext:clang_vla] */
