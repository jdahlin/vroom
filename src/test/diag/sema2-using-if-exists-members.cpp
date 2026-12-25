/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:clang_using_declarator_attributes] using_if_exists in a class and
   its templates, and where the attribute may not be written */
#define UIE __attribute__((using_if_exists))
namespace N { }
namespace A { using N::x UIE; }
namespace B { using A::x; }
using A::x;
struct E {};
struct D : E { using E::m UIE; };
struct F : D { using D::m; };
struct G : D { using D::m UIE; };
struct H : D { void f() { m(); this->m(); D::m(); } int k = m; };
struct I : D { int m; int f() { return m; } };
struct J : E { using E::m UIE; int m; };
struct K : E { int m; using E::m UIE; };
struct L : E { using E::m UIE; void m(); };
struct P { int q; };
struct Q : P { using P::q UIE; int f() { return q; } };
template <class T> struct R : T { using T::m UIE; int f() { return this->m; } };
R<E> re; int i1 = re.f();
struct M { int m; }; R<M> rm; int i2 = rm.f();
struct S { ~S(); }; struct T : S { using S::S UIE; };
void h() { using N::y UIE; y; { int y; y; } }
