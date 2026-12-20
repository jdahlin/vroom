/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2 T5: references refused until a later step */
int x = 1;
int &(&a) = x;                 /* [dcl.ref]/5 forbids; clang accepts */
const int &b = 1;              /* [dcl.init.ref]/5.3: a temporary */
int &&c = 1;
int &h(int &p);
int i = h(x);                  /* [over.ics.ref]: analysed */
constexpr const int &j = x;    /* [dcl.constexpr] */
struct S {
    int &member;               /* [class.default.ctor] */
};
