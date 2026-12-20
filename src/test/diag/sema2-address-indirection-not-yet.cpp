/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T13: & and * refused until a later step */
int x;
int h(int);
long h(long);
int (*hp)(int) = h;            /* [over.over]: an overload set's address */
constexpr int *cp = &x;        /* [expr.const]: an address constant */
int a[3];
const int (*ca)[3] = &a;       /* [conv.qual]: through an array */
