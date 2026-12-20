/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T10: typedef-names, on clang's lines */
typedef int F(int);
typedef long F(int);           /* [dcl.typedef]/6 */
using V = int;
using V = long;
typedef F H[2];                /* [dcl.array]/1 */
F nf();                        /* [dcl.fct]/11 */
F g;
long g(int);                   /* [over.load] */
using W = int &;
using W2 = W *;                /* [dcl.ptr]/4 */
int V;                         /* [basic.scope.declarative]/4 */
