/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only -pedantic-errors */
/* [dcl.dcl], [temp], [class]: declarations that declare nothing they may, in
   clang's words */
namespace n1
{
class Y { ~Y(); };
class Z {
  ~Y();
};
}
namespace n2
{
class X { ~X(); };
X::~Y() {}
}
namespace n3
{
struct X { ~X(); };
struct Y { friend X::~Y(); friend X::~X(); };
}
namespace n4
{
namespace A { void Af(); int v; }
void g() { void A::Af(); }
}
namespace n5
{
namespace A { void Af(); int v; }
void g() { int A::v; }
}
namespace n6
{
class C2 { void f5(int); };
typedef void C2::f5(int);
}
namespace n7
{
namespace N { typedef int type; }
typedef int N::type;
}
namespace n8
{
struct A { };
typedef int A::B;
}
namespace n9
{
template <typename T> constexpr class TC1 {};
constexpr class C1 {};
constexpr enum E1 {};
class C2 {} constexpr;
enum E2 {} constexpr;
constexpr int;
constexpr struct S;
}
namespace n10
{
struct S { operator int(); };
struct T { const operator int(); };
struct U { int operator int(); };
struct V { static operator int(); virtual operator int(); };
}
namespace n11
{
template<class T> void f(const T::type, int);
}
namespace n12
{
template<typename T> struct A { ~A(); };
template<typename T> A<T>::~A<T>() {}
}
namespace n13
{
auto (*c()) -> int;
}
namespace n14
{
auto (*p) -> int;
}
namespace n15
{
template<class T> int x = 1;
template<> static int x<int> = 2;
}
namespace n16
{
template<class T> void f();
template<> static void f<int>();
}
namespace n17
{
template<class T> void f() {}
template<class T> void f<T*>() {}
}
namespace n18
{
struct S {};
template<class T> void operator+(S, T) {}
template<class T> void operator+<T*>(S, T*) {}
}
namespace n19
{
template<int I> int v1;
template<class T> int v1;
}
namespace n20
{
template<class T> int missing_args;
template int missing_args;
}
namespace n21
{
template<class T> T a;
int a<int>;
}
namespace n22
{
template<class T> T a;
template int a<int, int>;
}
namespace n23
{
enum class E1 : int;
enum E1;
}
namespace n24
{
enum E2;
}
namespace n25
{
struct A;
int A::c;
}
namespace n26
{
struct A { enum E { a }; };
int A::a;
}
namespace n27
{
enum E {};
struct E::S {};
}
namespace n28
{
struct A { template<class T> operator T*(); template<class T> operator T(); };
void f() { A().operator auto *(); }
}
namespace n29
{
struct A {};
void f(A a) { a.~decltype(auto)(); }
}
namespace n30
{
consteval class C1 {};
constinit class C2 {};
consteval int;
constinit int;
struct X { constexpr struct Y {}; constexpr int; constexpr enum E {}; };
constexpr enum class F {};
constexpr union U {};
}
namespace n31
{
template<class T> struct A;
template<int> struct A;
}
namespace n32
{
template<class T> struct A;
template<class T, class U> struct A;
}
namespace n33
{
template<class T, class U> struct A;
template<class T> struct A;
}
namespace n34
{
template<class T> struct A;
template<class... T> struct A;
}
namespace n35
{
template<class... T> struct A;
template<class T> struct A;
}
namespace n36
{
template<int> struct A;
template<long> struct A;
}
namespace n37
{
template<template<class> class T> struct A;
template<template<int> class T> struct A;
}
namespace n38
{
template<template<class> class T> struct A;
template<class T> struct A;
}
namespace n39
{
template<class T> concept C = true;
template<C T> struct A;
template<class T> struct A;
}
namespace n40
{
struct Q {};
void Q<int>();
}
namespace n41
{
void f<int>() {}
}
namespace n42
{
template<class T> void f(T);
void f<int>(int) {}
}
namespace n43
{
template<class T> struct A { void f(); };
template<class T> template<class U> void A<T>::f<U>() {}
}
namespace n44
{
namespace N { template<class T> void f(); }
template<class T> void N::f<T*>() {}
}
namespace n45
{
const f(int);
}
namespace n46
{
const x;
inline y;
}
namespace n47
{
struct S { const f(); explicit g(); };
}
namespace n48
{
enum class E { a };
int E::a;
}
namespace n49
{
enum E : int;
int E::a;
}
namespace n50
{
struct A { template<class T> operator T*(); template<class T> operator const T*(); };
void f() { A().operator const int *(); A().operator int *(); }
}
namespace n51
{
struct A { int x; };
void f(A a) { a.~auto(); }
}
namespace n52
{
template<class T> void f(const typename T::x, const T::y = 1);
}
namespace n53
{
template<class T> const T::y f();
template<class T> struct A { const T::y a; };
}
