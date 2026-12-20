/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T6: arrays ([dcl.array]); accepted, as clang does */
constexpr int n = 4;
int a[3];
extern int a[3];
int b[n];                      /* a constexpr variable's value */
extern int b[4];
int *c[2][4];                  /* an array of 2 arrays of 4 pointers */
extern int *(c[2])[4];
typedef int *Row[4];
extern Row c[2];               /* [dcl.array]/3: the last suffix innermost */
int (*d)[5];                   /* a pointer to an array */
extern int e[];                /* [dcl.array]/4: unknown bound */
int e[6];                      /* [basic.link]/11: the bound completes */
extern int e[];
extern int e[6];
int f[7];
extern int f[];
typedef int Pair[2];
Pair g;
extern int g[2];
extern const Pair h;           /* [basic.type.qualifier]/3 */
extern const int h[2];
struct Incomplete;
extern Incomplete i[2];        /* a declaration, no definition */
struct S {
    int member[3];
    Pair pair;
};
