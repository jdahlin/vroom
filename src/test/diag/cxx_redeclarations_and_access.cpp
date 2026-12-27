//% flags -std=c++20 -Wno-everything -Wextra-qualification -Wmissing-exception-spec -ferror-limit=0
/* rules clang has, on forms the programs of the other tests do not reach: the
   neighbours of cxx_extra_qualification.cpp, cxx_extern_void_variable.cpp,
   cxx_missing_exception_specification.cpp, cxx_class_after_using_class.cpp and
   cxx-using-protected-nested-private-base.cpp */

namespace probe_q {
namespace N { template <class T> void f(T) {} template <class T> struct C {}; template <class T> int v = 1;
template void N::f<int>(int); template struct N::C<int>; template int N::v<int>;
template <> void N::f<long>(long) {} template <> struct N::C<long> {}; template <> int N::v<long> = 1;
enum E : int; enum N::E : int {}; struct X { static int s; void m(); }; int N::X::s = 0; void N::X::m() {}
inline namespace I { void g(); } void N::g() {} extern int k; int ::probe_q::N::k = 1; }
void h(); void ::probe_q::h() {} struct Y; struct ::probe_q::Y {}; void i(int, int = 1) ;
struct F { friend void i(int = 0, int); friend void j(int = 1) {} }; void i(int, int);
}

namespace probe_n {
int a() __attribute__((nothrow));
int a() noexcept;
int b() __attribute__((nothrow));
int b();
int c();
int c() __attribute__((nothrow));
int d();
__attribute__((nothrow)) int d();
}

namespace probe_u {
namespace X { struct A; enum E : int; void f(); struct B{}; template<class T> struct TT; template <class T> void ft(T); }
namespace X { using X::A; struct A {}; using X::E; enum E : int { q }; }
namespace Y { using X::f; struct f {}; using X::B; struct B *p; int B; }
namespace Z { using X::TT; template<class T> struct TT {}; }
struct Ba { struct In {}; enum En {}; }; struct De : Ba { using Ba::In; struct In {}; using Ba::En; enum En {}; };
struct Bb { constexpr constexpr Bb() {} consteval constexpr int f(); };
consteval constexpr int g() { return 1; }
}

namespace probe_v {
extern void v; struct I; extern I i; extern void va[]; static void s; void f() { extern void w; void x; }
struct S { static void m; static const void n; void q; };
template <class T> struct U { static void m; static T t; }; U<void> uv; 
template <class T> extern void vt;
}

namespace probe_a {
class Base { protected: struct Seg { static constexpr int k = 1; }; };
struct Mid : Base { using Base::Seg; };
struct Derived : private Mid {};
struct Pub { struct Seg { static constexpr int k = 1; }; };
struct D2 : private Pub {};
int a = Derived::Seg::k;
Derived::Seg b;
int c = D2::Seg::k;
D2::Seg d;
}

namespace probe_a3 {
class P { struct Seg { static constexpr int k = 1; }; struct T { using U = int; }; };
int c = P::Seg::k;
P::T::U u;
int d = sizeof(P::Seg);
struct Pub { struct Seg { static constexpr int k = 1; }; };
struct D2 : private Pub {};
struct D4 : D2 {};
D2::Seg s;
int e = D2::Seg::k;
int f = D4::Seg::k;
}

namespace probe_a2 {
enum class E { a };
class X { template <class T> using A = T; using B = E; template <class T> struct C { using T2 = E; }; };
struct B0 { protected: template <class T> using P = T; };
class D : B0 { public: using B0::P; };
class D3 : B0 { };
using enum X::A<E>;
X::A<E> a;
X::B b;
using enum X::B;
X::C<int> c;
using enum X::C<int>::T2;
D3::P<E> e;
D::P<E> f;
}
