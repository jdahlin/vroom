/* diag-vxx-flags: -std=c++23 -Wall */
/* what libc++'s .verify.cpp tests found in templates: errors as clang words them for bases, members, casts and types named with the arguments */
namespace e1 {
template <class S> struct base { virtual ~base(); virtual int ov(); };
template <class C, class T> struct buf; 
template <class C, class T> struct io : base<C> { static_assert(sizeof(C) == sizeof(T), "mismatch"); virtual ~io(); };
template <class C, class T> struct is : virtual public io<C, T> { ~is() override; int other() override; int ov() override; };
template struct is<char, int>;
struct inc; template <class T> struct d : T { ~d() override; void f() override; }; struct pl {}; template struct d<pl>;
}
namespace e5 {
template <class T, T v> struct ic { static constexpr T value = v; };
template <class T> struct ts;
template <class T, class...> using en = T;
template <class T> struct ts<en<const T, decltype(ts<T>::value)>> : ic<unsigned long, ts<T>::value> {};
struct A {}; struct B {}; struct C {}; struct D {}; struct E {};
template <> struct ts<A> { static unsigned long value; };
template <> struct ts<B> { static void value() {} };
template <> struct ts<C> {};
template <> struct ts<D> { void value(); };
template <> struct ts<E> { unsigned long value; };
void f() { (void)ts<const A>::value; }
void g() { (void)ts<const B>::value; }
void h() { (void)ts<const C>::value; }
void i() { (void)ts<const D>::value; }
void j() { (void)ts<const E>::value; }
}
namespace e6 {
template <class T> struct handle { T *p; handle(T *q); handle(); };
template <class T> struct ext { ext(); };
template <class T> struct acc { using data_handle_type = handle<T>; };
template <class T, class U> struct md { using data_handle_type = typename acc<T>::data_handle_type; using e_t = ext<T>; data_handle_type h; e_t e;
 md(const md<U, U> &o) : h(o.h), e(o.e) { } md(); };
struct S { using H = handle<const int>; H h; ext<int> e; S(handle<int> x) : h(x), e(x) {} };
md<int, int> m; md<const int, int> k(m);
}
namespace e8 {
template <class T, class U> T mk(U &&u) { return T(static_cast<U&&>(u)); }
template <class T> T mk2(char c) { return static_cast<T>(c); }
struct K { K(int); };
void g(char c) { mk<const int &>(c); mk<const int&>('a'); mk<K &&>(1); mk2<const int &>(c); }
const int &q(char c) { return c; } const int &q2(char c) { return (const int &)c; } int &&q3() { return 3; } 
}
namespace e11 {
template <class T> struct al { using vt = T; };
template <class T> void ch() { typedef typename al<T>::pointer A; typedef typename al<T>::cp B; typedef typename al<T>::template rebind<int>::other C; }
void g() { ch<char>(); ch<int>(); ch<void>(); }
}
namespace e13 {
namespace std { template <class C, class A> class bs { C c; public: constexpr bs() : c() {} }; using string = bs<char, int>; template <class T, class U> struct pair { T a; U b; }; template <class T, unsigned long N> struct array { T a[N]; }; }
struct Nl { Nl() {} };
template <class T, class U, std::pair<T, U> P> struct t1 {}; template <class T, unsigned long S, std::array<T, S> P> struct t2 {};
using A = t1<std::string, std::string, std::pair<std::string, std::string>{}>;
using B = t2<std::string, 2, std::array<std::string, 2>{}>;
using C = t2<Nl, 1, std::array<Nl, 1>{}>;
template <std::array P> struct t3 {}; template <auto P> struct t4 {};
using D = t3<std::array<std::string, 2>{}>;
using E = t4<std::array<std::string, 2>{}>;
using F = t3<std::array<Nl, 1>{}>;
using s = std::string; using G = t4<std::array<s, 2>{}>; using H = t1<s, int, std::pair<s, int>{}>;
using ar = std::array<s, 3>; using I = t4<ar{}>; constexpr ar con{}; using J = t4<con>;
}
namespace e14 {
struct X { X(const X&) = delete; X(int); }; 
template <class S, class P, class... A> struct op { op(S &, A...); };
struct sp {}; template <class S, class... A> auto f(S &s, A &&...a) { using Ptr = int *; return op<S, Ptr, A &&...>(s, 1); }
template <class T> auto g(T t) { return op<T, int, int>(t); }
void h() { sp s; f(s); f(s, 3); f(s, 3, 'c'); g(s); }
}
