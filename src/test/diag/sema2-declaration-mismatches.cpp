/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
/* declarations that differ from what they redeclare, specialize or befriend */

namespace n1 {
template<typename T> constexpr T f5(T);
template<typename T> T f5(T);
constexpr int f7();
int f7();
int g7();
consteval int g7();
} // namespace n1

namespace n2 {
decltype(auto) *f3();
const decltype(auto) f4();
decltype(auto) &f9();
decltype(auto) (&f10())[10];
} // namespace n2

namespace n3 {
int v __attribute__((unavailable));
struct S { int m __attribute__((unavailable("no"))); static int s __attribute__((unavailable)); int ok; };
int a = v; int b(S s) { return s.m + s.ok; } int c = S::s;
int d __attribute__((unavailable)) = v;
} // namespace n3

namespace n4 {
template <int N> struct F {};
struct A { template <class T> friend struct F; };
} // namespace n4

namespace n5 {
template <int N> struct F {};
struct A { template <int N, int M> friend struct F; };
} // namespace n5

namespace n6 {
template <class T> requires true struct F {};
struct A { template <class T> friend struct F; };
} // namespace n6

namespace n7 {
namespace N { template <class T> requires true struct F {}; }
struct A { template <class T> requires (sizeof(T) == 1) friend struct N::F; };
} // namespace n7

namespace n8 {
template <class T> struct D { friend T::S::~V(); };
struct B { struct S { struct V {}; }; };
D<B> d;
} // namespace n8

namespace n9 {
struct base { template <int N, int M> int foo() { return 1; } };
struct bar : base { using base::foo; template <int N> int foo() { return 2; } };
void func() { bar f; f.foo<10>(); f.foo<10, 10>(); }
} // namespace n9

namespace n10 {
struct NT { NT(); ~NT(); }; struct S { int a; NT b; }; struct T { S s; };
S f(); T t1 = {.s = f()}; T t2 = {.s = f(), .s.a = 0};
} // namespace n10

namespace n11 {
template <class T> struct X0 {};
template class X0<double> { };
template struct X0<int> {};
} // namespace n11

namespace n12 {
template <class T> struct Foo;
template <> struct Foo<int> { template <class U> struct Bar {}; int f(); };
template <> template <> struct Foo<int>::Bar<void> {};
template <> int Foo<int>::f() { return 1; }
} // namespace n12

namespace n13 {
template <class T> struct S { enum E : T; enum E : T { X = 300 }; enum class G : T; enum class G : T { Y }; };
S<int> ok; static_assert(S<int>::X == 300 && int(S<int>::G::Y) == 0);
S<char> bad;
} // namespace n13

namespace n14 {
namespace NS { typedef int x; }
struct B { typedef int x; int y; };
template <class T> struct S : T { [[deprecated]] using typename T::x; using T::y [[deprecated]]; };
S<B> s;
} // namespace n14

namespace n15 {
struct __attribute__((unavailable)) Gone { int m(); }; Gone g; __attribute__((unavailable)) Gone h;
} // namespace n15

namespace n16 {
enum __attribute__((packed)) E { X, Y }; static_assert(sizeof(E) == 1 && sizeof(+X) == 4);
enum __attribute__((packed)) E2 { X2 = -1, Y2 = 200 }; static_assert(sizeof(E2) == 2);
enum __attribute__((packed)) E3 { X3 = 65535 }; static_assert(sizeof(E3) == 2);
enum __attribute__((packed)) E4 { X4 = 65536 }; static_assert(sizeof(E4) == 4);
template <class T> struct S { enum __attribute__((packed)) E { X = sizeof(T) }; }; static_assert(sizeof(S<int>::E) == 1);
} // namespace n16
