/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: conversions the model does not have yet */
double d1 = 1;                 /* [conv.fpint] */
float f1;
double d2 = f1;                /* [conv.fpprom] */
int i1 = d2;                   /* [conv.fpint] */
int v(int, ...);
int h()
{
    return v(1, f1);           /* [expr.call]/12: float to double */
}
float f2 = d2;                 /* [conv.fpconv]: double to float */
char nc = 3;
const int k2 = nc;             /* a promotion of no constant */
int a2[k2];                    /* [ext:clang_vla] */
