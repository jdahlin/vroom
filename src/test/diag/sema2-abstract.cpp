/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T7: abstract declarators ([dcl.name]) as unnamed parameters;
   accepted, as clang does */
void a(int *, int **, int (*)[2], int &, int (*));
void a(int *p, int **q, int (*r)[2], int &s, int *t);
void b(const int *const *);
void b(const int *const *p);
void c(int &&);
void c(int &&p);
void d(int (&)[2]);            /* a reference to an array */
void e(int *);                 /* overloads: other parameter types */
void e(int **);
void e(int (*)[3]);
typedef int *P;
void f(P *);
void f(int **p);
