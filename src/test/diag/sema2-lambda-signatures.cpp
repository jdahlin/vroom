/* diag-vxx-flags: -ferror-limit=0 -std=c++20  -fsyntax-only */
/* lambda-expressions in signatures, captures, default arguments, vector operands of classes */

namespace n1 {
template <class T> struct P { static auto f() { return J; } static constexpr auto r = f; static constexpr int J = sizeof(T); };
template struct P<int>;
} // namespace n1

namespace n2 {
template <class T> struct P { static auto f() { return J; } static constexpr int J = sizeof(T); static constexpr auto r = f; };
template struct P<int>; static_assert(P<char>::r() == 1);
} // namespace n2

namespace n3 {
template <class T> struct S { template <int> constexpr int f() { return 1; } template <> consteval int f<1>() { return 2; } template <> int f<2>() { return 3; } };
static_assert(S<int>().f<1>() == 2);
static_assert(S<int>().f<2>() == 3);
} // namespace n3

namespace n4 {
struct C { static C &f(); C(const C &, C = f()); };
} // namespace n4

namespace n5 {
struct C { static C &f(); C(const C &); int g(int a = h(1)); static int h(int b, int c = 3); };
} // namespace n5

namespace n6 {
typedef int V __attribute__((vector_size(16))); struct CV { operator V() const; }; struct CI { operator int() const; };
void g(CV c, CI i, V v) { (void)(c + i); (void)(c % c); (void)(c == c); v = c + c; v += c; }
} // namespace n6

namespace n7 {
void f() { int a = 1, b = 2;
    (void)[&a](auto c) { return b + [&a](auto) { 
        return a;
    }(0); }(0);
    (void)[&b](auto c) { return b + [](auto) {   
        return a;  
    }(0); }(0); 
}
} // namespace n7

namespace n8 {
template <class T> auto f(T) -> decltype(noexcept([] {})); template <class T> auto f(T) -> decltype(noexcept([] {})); 
template <class T> int g(decltype(sizeof([] { return T(); }))); int a = g<int>(3);
} // namespace n8

namespace n9 {
template <class T> auto h(T t) -> decltype([](auto x) { return x; }(t)); int b = h(3); int *c = h(4);
} // namespace n9

namespace n10 {
template <class T> struct A { decltype(noexcept([] {})) m; decltype([] { return T(); }()) n; }; A<int> x; int *p = x.n; bool *q = x.m;
} // namespace n10

namespace n11 {
template <class T> auto s(T) -> decltype([] { T::invalid; }()); void s(...); void t() { s(1); }
} // namespace n11

namespace n12 {
struct C { static C &f(); C(const C &); int g(int a = h(1)); static int h(int b, int c = 3); };
} // namespace n12

namespace n13 {
struct C { static C &f(); C(const C &, C = f()); };
} // namespace n13

namespace n14 {
struct S { static auto f(int v) -> decltype([&] { return v; }()); 
int a[sizeof([=] {})]; 
using T = decltype([&] {}); 
static auto h(auto v) -> decltype([&] { return v; }()); 
static auto i(auto v) -> decltype([&] () -> decltype(v) {}()); 
template <class T> auto g(int a = sizeof([&] {})) -> decltype([=] {}); 
template <class T> auto j(T v) -> decltype([&] { return v; }()); 
template <class T> auto k(T v) requires (sizeof([&] { return v; }) > 0); 
template <class T> auto l(int (*p)[sizeof([=] {})]) ; 
template <class T = decltype([&] {})> auto m() ; 
};
} // namespace n14
