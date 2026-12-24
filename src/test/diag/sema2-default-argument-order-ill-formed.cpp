/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.fct.default]/4: in a member function too, each parameter after one with a default argument has one; /3: a function parameter pack has none */
struct M { void f(int a = 1, int b); M(int a = 1, int b); static void s(int = 1, int); };
template <class T> struct P { void f(int a = 1, int b); };
template <class... T> void f(T... t = 1);
template <class... T> struct S { void f(T... t = 1); };

/* a pack or an ellipsis may follow, and a later declaration adds one */
template <class... T> struct Fine { void f(int a = 1, T... t); void g(int a = 1, ...); };
struct N { void f(int a, int b = 2); };
void N::f(int a = 1, int b) {}
void g(N n) { n.f(); }
