/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 analyses each declaration as the parser finishes it: the ones
   before a syntax error are analysed (a refusal and an error here), the
   ones after it are not, and lowering does not run */
[[]];                 /* refused: an attribute-declaration */
int a;
int a = 1, a = 2;     /* [basic.def.odr]/1 */
int b = ;             /* syntax error */
int c, c = 1, c = 2;  /* after the error: not analysed */
