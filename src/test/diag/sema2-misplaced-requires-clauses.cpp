/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.decl]/4: a requires-clause where the declarator declares no templated
   function, or inside its parentheses */
using T = void ();
void (f7n()) requires true;
void (f8n() requires true);
T xn requires true;
struct S { T m1 requires true, m2 requires true; };
template <typename> void (f8() requires true);
void (*(f9 requires (true)))();
void (*pf)() requires true;
void g1(int (*d)() requires false);
void g2(int (*(*d)())() requires true);
void g3(int (*(*d)(int) requires true)() );
template<typename U> struct Foo { T x requires true; };
template<typename> struct S2 { T m1 requires true, m2 requires true; };
int x requires true;
using T2 = void();
T2 y requires true;
