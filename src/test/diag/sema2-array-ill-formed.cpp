/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T6: arrays the standard forbids, on clang's lines */
int x;
int a[];                       /* [basic.def]/5: incomplete */
int &b[2];                     /* [dcl.array]/1: of references */
void c[2];                     /* of void */
int d[2][];                    /* of an array of unknown bound */
int e[2]();                    /* of functions */
int f()[2];                    /* [dcl.fct]/11: returning an array */
typedef int Pair[2];
Pair g();
int h[2] = 0;                  /* [dcl.init]/17.5 */
int i[3];
extern int i[4];               /* [basic.link]/11 */
extern int j[];
extern long j[];
struct Incomplete;
Incomplete k[2];               /* [basic.def]/5 */
const int l[2];                /* [dcl.init]/7 */
const Pair m;
constexpr int n = n;           /* [expr.const]/5.8: not yet initialized */
