/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T9: pointers to functions ([dcl.fct]/1 around another
   declarator); accepted, as clang does */
int (*p)(int);
extern int (*p)(int);
int (*(q))(int);
extern int (*q)(int);
int (**pp)(int, ...);
int (*table[3])(int);              /* an array of pointers to functions */
int (*f())(int);                   /* a function returning one */
int (*f())(int);
int (*(*m)(long))(int);            /* a pointer to such a function */
extern int (*(*m)(long))(int);
void a(int g(int));                /* [dcl.fct]/5: the parameter's type */
void a(int (*g)(int));             /* is the pointer, named or not */
void a(int (*)(int));
void b(int (*)(int));
void b(int (*)(long));             /* an overload */
int (*s)(int) = p;                 /* copy-initialized from its type */
void c(int (*g)(int x), int x);    /* g's x is not c's */
