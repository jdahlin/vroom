/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T8b: function types ([dcl.fct]/1) as parameters, adjusted to
   pointers ([dcl.fct]/5); accepted, as clang does */
void a(int g(int));
void a(int (int));                 /* abstract: the same type */
void a(int h(const int));          /* its parameter's cv deleted */
void b(int g());
void b(int g(void));
void c(int g(int, ...));           /* the ellipsis is part of it */
void c(int (int));
void d(int g(int *));
void d(int g(int []));             /* its parameter adjusted too */
void e(int (int));
void e(int (long));                /* another function type: overloads */
void e(long (int));
void f(int g(int x), int x);       /* g's x is not f's */
int k(int (int, ...));             /* overloads only by the ellipsis */
void k(int (int));
