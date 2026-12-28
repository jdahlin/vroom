/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */

/* [dcl.fct]/2, [dcl.spec.auto]: trailing return types and placeholders */
namespace n1
{
void f(auto); template<> void f(auto);
}
namespace n2
{
template<typename T> struct A { void g(auto); }; template<typename T> void A<T>::g(auto) { } template<> void A<int>::g(auto) { }
}
namespace n3
{
template<typename T> struct A { void g(auto); }; template<> template<> void A<long>::g(auto) { }
}
namespace n4
{
decltype(auto) f4(auto (*x)(auto y)) { return x; }
}
namespace n5
{
decltype(auto) f5(void (*x)(decltype(auto) y)) { return x; }
}
namespace n6
{
decltype(auto) f7(auto (*x)() -> int) { return x; } int foo(); void bar(); using X = decltype(f7(foo)); using Y = decltype(f7(bar));
}
namespace n7
{
template<class T> concept C = true; void f4(C auto (*x)(C auto y));
}
namespace n8
{
template<class T> concept C = true; void f6(C auto (*x)() -> int);
}
namespace n9
{
struct AStruct {}; void a_struct(AStruct auto);
}
namespace n10
{
void f(int n) { (void)static_cast<auto>(n); }
}
namespace n11
{
void f(int n) { (void)(auto)(n); }
}
namespace n12
{
void f(int n) { (void)sizeof(auto); }
}
namespace n13
{
template<class T> struct U {}; U<auto> v;
}
namespace n14
{
enum E : auto {};
}
namespace n15
{
using A = auto;
}
namespace n16
{
typedef auto B;
}
namespace n17
{
const auto b() -> int;
}
namespace n18
{
void g(auto (*fp)() -> int);
}
namespace n19
{
int Fn(); auto (*k)() -> int = Fn; auto (&l)() -> int = Fn; int x = k() + l();
}
namespace n20
{
int Fn(); auto p = 0, (*r)() -> int = Fn;
}
namespace n21
{
auto a = 0, b() -> int;
}
namespace n22
{
auto b() -> int, d = 0;
}
namespace n23
{
auto e() -> int, f() -> int;
}
namespace n24
{
auto g(), h = 0;
}
namespace n25
{
auto i = 0, j();
}
namespace n26
{
auto k(), l();
}
namespace n27
{
struct C; struct B {}; struct A { A(B (*)()); }; A a(B ()->C);
}
namespace n28
{
struct C {}; struct A { A(C (*)()); }; A b(auto ()->C);
}
namespace n29
{
int f(); auto (*fp)() -> int = f, i = 0;
}
namespace n30
{
template<class T> concept ErrorRequires = requires (ErrorRequires auto x) { x; };
}
namespace n31
{
template<class T> concept N = requires { requires requires (N auto y) { y; }; };
}
namespace n32
{
auto (*pf(int))() -> int; struct S { auto (*m)(int) -> long; auto (S::*n)(int) -> long; auto (*arr[3])() -> int; };
}
namespace n33
{
void f(auto (*)(int) -> int); void f2(auto (&)(int) -> int); typedef auto (*T)(int) -> int; using V = auto (*)(int) -> int;
}
namespace n34
{
auto f(auto (*x)() -> auto); auto g(int (*x)(auto)); int z = sizeof(int (*)(auto));
}
namespace n35
{
void f() { new auto; } void g() { try {} catch (auto e) {} } auto x[2] = {1, 2}; auto (*y)[2] = &x;
}
namespace n36
{
struct S { auto m; static auto n; auto k = 1; operator auto(); auto *p; }; template<auto *> struct Q;
}
namespace n37
{
int (*q)() -> int;
}
namespace n38
{
int *f() -> int; int (g)() -> int;
}
namespace n39
{
auto *f() -> int; auto &g() -> int; auto (h)() -> int; decltype(auto) i() -> int;
}

/* [class.qual]/2, [temp.deduct]/7: constructor names; deduction in order */
namespace n40
{
struct S {} * sp = new S::S;
}
namespace n41
{
struct U { int U; }; int u = U().U::U; struct U::U w;
}
namespace n42
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int>::W w1a; }
}
namespace n43
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int>::W::X w1a; W<int>::W<int>::X w1bx; }
}
namespace n44
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int>::W<int> w1b; }
}
namespace n45
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { typename W<int>::W w2a; }
}
namespace n46
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { typename W<int>::W::X w2a; }
}
namespace n47
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { typename W<int>::W<int> w2a; }
}
namespace n48
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int>::template W<int> w2a; }
}
namespace n49
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int>::template W<int>::X w2a; }
}
namespace n50
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { typename W<int>::template W<int> w2a; }
}
namespace n51
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { TT<W<int>::W> t; }
}
namespace n52
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { TTy<W<int>::W> t; }
}
namespace n53
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { TT<W<int>::WBase> tt3; TTy<W<int>::WBase> tt3a; }
}
namespace n54
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { TT<W<int>::template W> t; }
}
namespace n55
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { TT<W<int>::template WBase> tt4; }
}
namespace n56
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int> w; (void)w.W::W::n; }
}
namespace n57
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int> w; (void)w.W<int>::W::n; }
}
namespace n58
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int> w; (void)w.W<int>::W<int>::n; }
}
namespace n59
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; void f() { W<int> w; (void)w.W<int>::template W<int>::n; }
}
namespace n60
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { typename W::W w2a; } template void f<W<int>>();
}
namespace n61
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { typename W::template W<int> w2a; } template void f<W<int>>();
}
namespace n62
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { TTy<typename W::W> tt2; } template void f<W<int>>();
}
namespace n63
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { TT<W::template W> tt3; } template void f<W<int>>();
}
namespace n64
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { typename W::W::X w2ax; typename W::template W<int>::X w4x; TTy<typename W::WBase> tt4; TT<W::template WBase> tt5; } template void f<W<int>>();
}
namespace n65
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { W w; (void)w.W::W::n; } template void f<W<int>>();
}
namespace n66
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { W w; (void)w.W::template W<int>::n; } template void f<W<int>>();
}
namespace n67
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { W w; (void)w.template W<int>::W::n; } template void f<W<int>>();
}
namespace n68
{
template<template<typename> class> class TT {}; template<typename> class TTy {}; template<typename T> struct WBase {}; template<typename T> struct W : WBase<T> { typedef int X; int n; }; template<class W> void f() { W w; (void)w.template W<int>::template W<int>::n; } template void f<W<int>>();
}
namespace n69
{
template <typename T, int I> struct C; template <typename T> struct C<T, T::value>;
}
namespace n70
{
auto d({1});
}
namespace n71
{
auto d({1, 2});
}
namespace n72
{
void f() { [d({1})] {} (); }
}
namespace n73
{
void f() { [d({1,2})] {} (); }
}
namespace n74
{
struct N { N(int) noexcept; }; struct T { template <typename = int> T() noexcept(false) {} }; struct M : N { T c; using N::N; }; static_assert(!__is_nothrow_constructible(M, int), "");
}
namespace n75
{
struct N { N(int) noexcept; }; struct T { template <typename = int> T() noexcept(false) {} }; struct M : N, T { using N::N; }; static_assert(!__is_nothrow_constructible(M, int), "");
}
namespace n76
{
struct T { template <typename = int> T() noexcept(false) {} }; struct M { T c; }; static_assert(!__is_nothrow_constructible(M), "");
}
namespace n77
{
struct X { constexpr X() = default; union {}; }; union A { union {}; constexpr A() {} }; constexpr A a = A(); void f() { union {}; }
}
namespace n78
{
struct D { union {}; }; struct X { friend constexpr D::D() noexcept; }; constexpr D d = D();
}
namespace n79
{
template<typename T> struct Z { typedef typename T::x xx; }; template<typename T> typename Z<T>::xx f(void *, T); template<typename T> void f(int, T); struct A {} a; void g() { f(1, a); }
}
namespace n80
{
template <class T> struct A { using X = typename T::X; }; template <class T> typename T::X f(typename A<T>::X); template <class T> void f(...) { } void h() { f<int>(0); }
}
namespace n81
{
template <class T> struct A { using X = typename T::X; }; template <class T> auto g(typename A<T>::X) -> typename T::X; template <class T> void g(...) { } void h() { g<int>(0); }
}
namespace n82
{
struct A {}; struct B { B(const A&) = delete; B(const B&) = delete; operator A(); }; B b({});
}
namespace n83
{
struct A {}; struct B { B(const A&); B(const B&); operator A(); }; B b({});
}
namespace n84
{
struct A {}; struct B { B(const A&); B(const B&); }; B b({});
}
namespace n85
{
template <typename> class Foo; struct S { template <typename> friend class Foo, int; };
}
namespace n86
{
template<class ...> struct C { struct Nested { }; }; struct S { template <typename ...Ts> friend class C<Ts>::Nested...; };
}
namespace n87
{
struct A { int i; char c; }; struct B { int i; alignas(8) char c; }; union U { A a; B b; }; union V { A a; alignas(64) B b; }; static_assert(!__is_layout_compatible(A, B)); static_assert(__is_layout_compatible(U, V));
}
namespace n88
{
struct AStruct {}; void a_struct(AStruct auto);
}

/* [temp.class.spec]/9.1: specialized non-type arguments */
namespace n89
{
template <typename T, int I> struct C; template <typename T> struct C<T, T::value>;
}
namespace n90
{
template <typename T, int I> struct C; template <typename T> struct C<T, T::value + 1>;
}
namespace n91
{
template <typename T, int I> struct C; template <typename T> struct C<T, sizeof(T)>;
}
namespace n92
{
template <typename T, int I> struct C; template <typename T> struct C<T, int(T::value)>;
}
namespace n93
{
template <typename T, int I> struct C; template <int I> struct C<int[I], I + 1>;
}
namespace n94
{
template <typename T, auto I> struct C; template <typename T> struct C<T, T::value>;
}
namespace n95
{
template <typename T, bool B> struct C; template <typename T> struct C<T, !T::value>;
}
namespace n96
{
template <typename T, bool B> struct C; template <typename T> struct C<T, T::f()>;
}
namespace n97
{
template <typename T, int B> struct C; template <typename T> struct C<T, T{}>;
}
namespace n98
{
struct S { template <typename> friend class Foo, int; int y; void f() { x; } };
}
namespace n99
{
struct S { friend class ; int y; void f() { x; } };
}
namespace n100
{
struct S { int a b; template <typename> friend class Foo, int; };
}

/* instantiation notes */
namespace n101
{
template<typename T> struct C { T error[-1]; }; template<typename T> void b(C<int> ci, T *p);
void b(...); void test_b() {
  b(0, 0);
  b<int>(0, 0);
}
}
namespace n102
{
template<typename T> struct C { T error[-1]; };
template<typename T> struct Id { typedef T type; }; template<typename T> void c(T, typename Id<C<T> >::type); void test_c() {
  c(0.0, 0);
}
}
namespace n103
{
struct T { int n; typedef int U; typedef T V; }; struct V : T::T {
    V() : T::T() {}
};
}
namespace n104
{
template<typename T> struct VT : T::T {
    VT() : T::T() {}
}; struct T { T(); }; template struct VT<T>;
}
namespace n105
{
template<typename T> struct C { C() noexcept(noexcept(T::n)); C(const C&) noexcept(noexcept(T::n)); };
struct E : C<int> {};
E e;
}
namespace n106
{
struct T { T(); }; void f() { T t = T::T(); T u((T::T())); (void)static_cast<T::T>(t); (void)sizeof(T::T); }
}
namespace n107
{
struct T { T(); }; struct S : T { T::T x; }; T::T g(T::T);
}

/* [ext:clang_later_edition_features]: C++26's friend A, Ts...; */
namespace friends
{
template<class...> struct P; struct A {}; struct B {};
struct C { friend A, B; friend struct D, A; friend int, long; friend struct E, struct F; };
template<class... Ts> struct G { friend Ts...; friend A, Ts...; friend typename Ts::type...; friend Ts; };
template<class T, class... Ts> struct H { friend T, Ts...; friend T...; friend P<Ts...>, P<Ts>...; friend A B; friend A, ; friend const A, B; friend A, const B; friend A*, B; friend class T, A;};
G<A, B> g;
struct I { friend A..., B; friend int x, A; friend A, void f(); friend enum Q, A; friend A, struct Z {}; int friend, A; friend; static friend A, B; friend auto, A; friend decltype(1), A; };
}
namespace combined
{
struct AStruct {}; void a_struct(AStruct auto);
struct A { AStruct auto x; }; AStruct auto y = 1; void f() { AStruct auto z = 1; }
}
