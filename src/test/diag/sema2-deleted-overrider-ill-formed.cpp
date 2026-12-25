/* diag-vxx-flags: -fsema2 -std=c++20 -fsyntax-only */
/* [class.virtual]/17 */
struct A { virtual void f(); virtual void g() = delete; virtual ~A(); };
struct B : A { void f() = delete; };
struct C : A { void g(); };
struct D : A { void g() = delete; };
struct E : A { void operator delete(void *) = delete; };
class P { ~P(); };
struct F : A { P p; };
struct G : E {};
template <class T> struct H : A { T t; };
unsigned long size = sizeof(H<P>);
