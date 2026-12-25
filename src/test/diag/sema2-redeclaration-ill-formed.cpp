/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T11: redeclarations across compound types, on clang's lines */
int e;
extern int e[2];               /* [basic.link]/11 */
int *f;
extern long *f;
extern int h[3];
int h[];
int h[3];                      /* [basic.def.odr]: h[] defined it */
int i[3];
int i[4];
extern long l[3];
int l[];                       /* another element: no bound taken */
int k(int *);
long k(int *);                 /* [over.load] */
