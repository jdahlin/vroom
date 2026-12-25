/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T11: redeclarations and overloads across compound types;
   accepted, as clang does */
void a(int *);
void a(const int *);               /* another parameter type */
void a(int *const);                /* the first again ([dcl.fct]/5) */
void b(int &);
void b(int &&);
void b(const int &);
void c(int (*)[3]);
void c(int (*)[4]);
void c(int (*)[]);
void d(int (*)(int));
void d(int (*)(int, ...));
void j(int[3]);                    /* all three: void j(int *) */
void j(int[4]);
void j(int *);
void n(int &);
void n(int);
extern int h[3];
int h[];                           /* [dcl.array]/3: int h[3] */
extern int h[3];
extern int u[];
int u[2];                          /* the bound given later */
extern int u[];
extern int u[2];
