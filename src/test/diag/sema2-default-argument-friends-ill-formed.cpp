/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.default]/4 of a lambda-expression, a friend and a friend function template; a friend's parameters are given default arguments by a later declaration */
auto l = [](int a = 1, int b) { return a; };
struct A { friend void f(A, int = 1, int) {} };
template <class T> struct F { friend void f(F, int = 1, int) {} template <class U> friend void g(F, U, int = 1, int) {} };

struct B { friend void g(B, int); friend void h(B, int, int); };
void g(B, int = 3);
void h(B, int, int = 1);
void h(B, int = 2, int);
void valid(B b) { g(b); h(b); }
auto m = [](int a = 1, auto... rest) { return a; };
