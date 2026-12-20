/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T8: what the adjustments make the same function, on clang's
   lines */
int a(int);
void a(const int);             /* [over.load]: the same parameters */
int b(int *const);
void b(int *);
int c(int [4]);
void c(int *);
int d(int *);
void d(const int *);           /* an overload: cv below the top */
int d(const int *p);
int e(int (*)[3]);
void e(int [][3]);
int f(int a, const int a);     /* [basic.scope.declarative]/4 */
