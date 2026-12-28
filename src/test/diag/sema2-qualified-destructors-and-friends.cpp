/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only -pedantic-errors */
/* [basic.lookup.qual]/6: the names of a qualified destructor;
   [class.friend]/9: a friend that is not accessible; [temp.local]/6 */
namespace n1
{
typedef enum { e } *E;
void f(E);
void g(E e) { f(e); }
}
namespace n2
{
typedef enum { e } *E;
void f(E);
void g(E e) { f(e); }
int x = y;
}
namespace n3
{
struct S { typedef enum { e } *E;
void f(E); };
void g(S s, S::E e) { s.f(e); }
}
namespace n4
{
struct B { int func() const; };
struct D : B {};
template<class T> struct M { template<class S> M(S (T::*)() const); }; M<D> x(&D::func);
}
namespace n5
{
struct B { int func() const;
int m; };
struct D : B {};
template<class T, class S> void g(S (T::*)() const, T*);
template<class S> void h(S D::*); D d;
void k() { g(&D::func, &d); h(&D::m);
int (D::*p)() const = &D::func; }
}
namespace n6
{
class A { void f(); };
class B { friend void A::f(); };
}
namespace n7
{
class A { template<class T> void f(); A(); ~A(); };
class B { friend A::A();
friend A::~A();
template<class T> friend void A::f(); };
}
namespace n8
{
template<class T> struct S { template<class U> struct X;
template<class U> void h(); };
template<class T> template<class U = void> struct S<T>::X {};
template<class T> template<class U = void> void S<T>::h() {}
}
namespace n9
{
struct A { template<class U> void h();
template<class U> struct X; };
template<class U = int> void A::h() {}
template<class U = int> struct A::X {};
}
namespace n10
{
struct B { template<class T> static void f(B); };
struct C : B { };
struct A { template<class T> void f(); };
struct Q : A, C {};
void g(B b) { C::f<3>(b); }
}
namespace n11
{
struct B {};
struct D : B {};
void f(D d) { d.D::~B(); }
}
namespace n12
{
struct B {};
struct D : B {};
template<class T> void f(T d) { d.D::~B(); }
template void f(D);
}
namespace n13
{
namespace N { template<class T> struct E {};
typedef E<int> F; }
void g(N::F f) { typedef N::F G; f.G::~E(); f.G::~F(); f.N::F::~E(); f.N::F::~G(); }
}
namespace n14
{
struct X { constexpr ~X();
constexpr X(); };
struct Y { friend constexpr X::X() noexcept;
friend constexpr X::~X(); };
}
namespace n15
{
struct Y { Y::Y(); Y::~Y();
void Y::f();
int Y::x; static int Y::s; Y::operator int(); };
}
namespace n16
{
template<class T> struct S { friend class T; };
}
namespace n17
{
template<class T> struct S { class T; };
}
namespace n18
{
template<class T> struct S { struct T {};
int T;
void f() { int T; } };
}
namespace n19
{
struct D;
typedef struct D E;
struct E {};
}
namespace n20
{
typedef int E;
struct E {};
enum E { a };
class E;
union E {};
}
namespace n21
{
template<_Atomic float ci> struct A;
template<_Atomic int ci> struct B;
template<class T> struct X { T t; };
template<X<_Atomic float>> struct C;
}
namespace n22
{
template<class T> struct A { enum B { x };
template<class U, B V> void g();
template<class U, B V> struct C; };
template<> template<class U, A<int>::B V> void A<int>::g() {}
template<> template<class U, A<int>::B V> struct A<int>::C {};
}
namespace n23
{
struct N { template<class U> struct S { struct Inner {}; }; };
template<class U> void f(typename N::S<U>::Inner *p) { typedef typename N::S<U>::Inner T; p->N::S<U>::Inner::~T(); }
template void f<int>(N::S<int>::Inner *);
}
namespace n24
{
template<class T> struct E { void f() { this->E::~E(); E::~E(); } };
void g(E<int> e) { e.E<int>::~E(); e.E<int>::~E<int>(); e.E::~E(); e.f(); }
}
namespace n25
{
namespace N { template<class T> struct E {};
struct B {};
typedef B C; }
void g(N::E<int> e, N::B b) { e.N::E<int>::~E(); b.N::B::~B(); b.N::B::~C(); b.N::C::~B(); b.N::C::~C(); }
}
namespace n26
{
namespace N { struct B {};
typedef B C; }
typedef N::B Z;
void g(N::B b) { b.N::B::~Z(); }
}
namespace n27
{
namespace N { struct B {};
typedef B C; }
typedef N::B Z;
void g(N::B b) { b.Z::~B(); }
}
namespace n28
{
namespace N { struct B {};
typedef B C; }
typedef N::B Z;
void g(N::B b) { b.Z::~C(); }
}
namespace n29
{
namespace N { struct B {};
typedef B C; }
typedef N::B Z;
void g(N::B b) { b.Z::~Z(); b.::Z::~Z(); }
}
namespace n30
{
namespace N { struct B {};
typedef B C; }
typedef N::B Z;
using N::C;
void g(N::B b) { b.N::C::~Z(); }
}
namespace n31
{
namespace N { struct B {}; }
struct D : N::B {};
void g(D b) { b.B::~B(); b.N::B::~B(); }
}
namespace n32
{
struct B {};
struct D : B {};
struct O {};
void g(D b) { b.D::~O(); }
}
namespace n33
{
struct B {};
struct D : B {};
struct O {};
void g(D b) { b.O::~O(); }
}
namespace n34
{
struct B {};
struct D : B {};
struct O {};
void g(B b) { b.B::~D(); }
}
namespace n35
{
struct B {};
struct D : B {};
template<class T> void g(T b) { b.T::~T(); b.B::~B(); }
template void g(D);
}
namespace n36
{
struct B {};
struct D : B {};
template<class T> void g(T b) { b.B::~T(); }
template void g(D);
template void g(B);
}
namespace n37
{
namespace N { struct B {}; }
typedef N::B Z;
struct D : Z { void f() { Z::~Z(); B::~B(); Z::~B(); } };
}
namespace n38
{
namespace N { struct B {}; }
typedef N::B Z;
struct D : Z { void f() { N::B::~Z(); } };
}
namespace n39
{
struct A { template<class T> static void f(A); };
void k(A a) { using A2 = A; A::f<3>(a); }
}
namespace n40
{
namespace C { struct B {};
template<class T> void g(B);
template<class T> void g(B,int); }
void k(C::B b) { using C::g; g<3>(b); }
}
namespace n41
{
namespace A { struct B {};
template<int X> void f();
template<int X> void g(B); }
namespace C { template<class T> void f(T t);
template<class T> void g(T t); }
void h(A::B b) { using C::g; g<3>(b); }
}
namespace n42
{
struct Y { Y(); Y::~Y(); };
}
namespace n43
{
struct Y { Y::~Y(); };
}
namespace n44
{
struct Y { Y::Y(); Y::Y(int) {} };
}
namespace n45
{
struct Y { Y::~Y() {} };
}
namespace n46
{
struct Y { Y::operator int(); };
}
namespace n47
{
struct Y { Y::operator int() { return 1; } };
}
namespace n48
{
struct Z;
struct Y { Z::Z(); };
struct Z {};
}
namespace n49
{
struct Z { Z(); ~Z(); };
struct Y { Z::Z(); };
}
namespace n50
{
struct Z { Z(); ~Z(); };
struct Y { Z::~Z(); };
}
namespace n51
{
struct Z { Z(); ~Z();
void f();
int x; };
struct Y { void Z::f(); };
}
namespace n52
{
struct Z { Z(); ~Z();
void f(); static int x; };
struct Y { int Z::x; };
}
namespace n53
{
struct Z { Z(); ~Z();
void f(); static int x; };
struct Y { void Z::f() {} Z::~Z() {} };
}
namespace n54
{
struct X {};
struct Y { friend X::~X();
friend constexpr X::~X();
friend X::X(); };
}
namespace n55
{
struct X {};
struct Y { friend X::~X() noexcept(false); };
}
namespace n56
{
struct X { ~X(); };
struct Y { friend X::~X(); };
struct Z { friend X::~Z(); };
}
