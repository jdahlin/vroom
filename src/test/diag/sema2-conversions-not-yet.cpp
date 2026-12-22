/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: conversions the model does not have yet */
long double l1;
double d1 = l1;                /* [conv.double]: long double to double */
int i1 = l1;                   /* [conv.fpint] of a long double */
long double l2 = 1.5L;         /* (accepted: the literal has its type) */
