/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T9: function pointers refused until a later step */
int g(int);
int (*p)(int) = 0;             /* [conv.ptr], T12 */
int (*q)(int) = g;             /* [conv.func], T13 */
int call(int (*f)(int)) { return f(1); }   /* [expr.call] */
