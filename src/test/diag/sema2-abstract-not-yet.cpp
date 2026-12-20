/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T7: abstract declarators refused until a later step */
void a(int (*)(int));          /* [dcl.fct], T9 */
void d(int * [[gnu::aligned(8)]]);   /* an attribute */
