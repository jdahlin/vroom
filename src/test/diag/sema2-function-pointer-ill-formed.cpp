/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T9: function declarators around others, on clang's lines */
int a(int (int));
void a(int (*)(int));          /* [dcl.fct]/5: the same parameter */
int (*f())(int);
long (*f())(int);              /* [over.load] */
int (*q)(int x, int x);        /* [basic.scope.declarative]/4 */
int (b[2])(int);               /* [dcl.array]/1 */
int (h())(int);                /* [dcl.fct]/11 */
int k()(int);
int m()[2];
int (*n)(long);
extern int (*n)(int);          /* [basic.link]/11 */
