/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// [abi:class-types] I, III: a nearly empty virtual base whose virtual
// table has groups of its own virtual bases (X, with Y's) as the primary
// base of G; and an indirect primary base (B, C's primary) whose empty
// subobjects count where C is placed (sizeof(G2) 24, as clang++'s).
#include <stdio.h>
struct Y { virtual int y() { return 1; } int n; };
struct X : virtual Y { virtual int x() { return 2; } };
struct G : virtual X { int y() { return 10; } int x() { return 20; } };
struct A { };
struct B : A { virtual int b() { return 3; } };
struct C : virtual B { };
struct D : virtual A { virtual int d() { return 4; } };
struct G2 : virtual C, virtual D, A { };
// G2's own A is at 8, clear of B's at 0: c is at 9, as clang++'s and g++'s
struct H2 : G2 { char c; };
__attribute__((noinline)) int call_y(Y *p) { return p->y(); }
__attribute__((noinline)) int call_x(X *p) { return p->x(); }
__attribute__((noinline)) int call_b(B *p) { return p->b(); }
__attribute__((noinline)) int call_d(D *p) { return p->d(); }
int main() {
    G g;
    G2 g2;
    printf("%d %d %d\n", (int)sizeof(G), (int)sizeof(X), (int)sizeof(G2));
    printf("%d %d %d %d\n", call_y(&g), call_x(&g), call_b(&g2), call_d(&g2));
    printf("%d %d %d %d\n", (int)((char *)(Y *)&g - (char *)&g),
           (int)((char *)(X *)&g - (char *)&g),
           (int)((char *)(B *)&g2 - (char *)&g2),
           (int)((char *)(D *)&g2 - (char *)&g2));
    H2 h2;
    printf("%d\n", (int)(&h2.c - (char *)&h2));
    return 0;
}
