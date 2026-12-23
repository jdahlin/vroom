/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.base.init]/4: two mem-initializers of one base, which a
   specialization makes of two dependent ones */
struct X {};
struct Y { Y(int = 0); };
template <class A, class B> struct D : A { D() : A(), B() {} };
D<X, X> d;
template <class A> struct E : A, Y { E() : A(), Y(1) {} };
E<X> ok;
template <class A, class B> struct F : A, B { F() : A(), B() {} };
F<X, Y> ok2;
template <class... T> struct P : T... { P() : T()... {} };
P<X, Y> ok3;
