/* diag-vxx-flags: -ferror-limit=0 -std=c++20 */
/* [basic.lookup.qual], [basic.lookup.unqual]: names in declarations and
   statements that the parser could not finish without knowing them */
namespace A { struct C { static int cx; int y; }; int ax; }
class I;

::A::ax::undef ex3;
A::undef1::undef2 ex4;
I::x::y ex5;
template <class T> A::ax::T ex6;
template <class T> T::undef7 ex7();
void f4(undef::C);
void f5(A::undef);

void f3()
{
    int N;
    N::x = 0;
    {
        typedef int A;
        A::ax = 0;
    }
    {
        typedef A::C A;
        A::ax = 0;
        A::cx = 0;
    }
    I::execute(0);
}

/* a member the class is analysed without */
class B {
    typedef C D;
    A::D::F;
    int q;
};
int g(B b) { return b.q; }

/* [expr.prim.id.qual]: a ':' where a :: is meant */
template <class T> struct foo {};
foo<A:C> colon;
A::C other = colon;

/* [dcl.meaning]/1 */
void p1(int A::C::x);
void p2(int (*A::C::x)(), int);
void k() { try { } catch (int A::x) { } }

/* [class.mfct]: a member declared again outside its class */
struct M {
    void f();
    void d() {}
    static int s();
    template <class T> void t();
    struct N { void g(); };
};
void M::f();
void M::d();
int M::s();
void M::N::g();
template <> void M::t<int>();
namespace NS { void h(); }
void NS::h();
