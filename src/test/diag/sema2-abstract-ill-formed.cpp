/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T7: abstract declarators the standard forbids, on clang's
   lines */
void a(int &*);                /* [dcl.ref]/5 */
void b(void &);                /* [dcl.ref]/1 */
void c(int [2][]);             /* [dcl.array]/1 */
void d(int &[2]);
int e(int *);
void e(int (*));               /* the same parameter types: [over.load] */
int f(int (*)[2]);
void f(int (*p)[2]);
