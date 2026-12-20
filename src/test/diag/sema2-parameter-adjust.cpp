/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T8: [dcl.fct]/5's adjustments of parameter types; accepted, as
   clang does */
int f(int);
int f(const int a) { return a; }   /* top-level cv: not the function's */
int g(int a[3]);                   /* an array: a pointer to its element */
int g(int *a);
int h(int a[]);
int h(int *b);
int i(const int a[2]);             /* the element keeps its cv */
int i(const int *a);
int j(int (*a)[3]);
int j(int a[2][3]);                /* only the outer array */
int k(int *const);
int k(int *);
int m(volatile int);
int m(int);
int n(int []);                     /* an abstract one too */
int n(int *);
int o(const int);
int p() { return o(1); }           /* called through the adjusted type */
