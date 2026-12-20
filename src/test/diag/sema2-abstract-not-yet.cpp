/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T7: abstract declarators refused until a later step */
void a(int (*)(int));          /* [dcl.fct], T9 */
void b(int *const);            /* [dcl.fct]/5, T8 */
void c(int []);                /* [dcl.fct]/5, T8 */
void d(int * [[gnu::aligned(8)]]);   /* an attribute */
