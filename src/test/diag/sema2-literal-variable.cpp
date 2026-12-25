/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]/10: a constexpr variable has a literal type */
struct V { constexpr V() : v(1) {} volatile int v; }; 
constexpr V v;
struct V2 { volatile int v; }; constexpr V2 v2{1};
struct V3 { V3(); int v; }; constexpr V3 v3{};
struct V4 { ~V4(); }; constexpr V4 v4{};
constexpr V *p = nullptr; constexpr V arr[2] = {};
struct S { static constexpr V v{}; static constexpr V3 w; };
template<class T> void f() { constexpr T t{}; static constexpr T u{}; } template void f<V>(); template void f<int>();
template<class T> constexpr T vt{}; int x = vt<V>.v;
struct Inc; constexpr Inc inc; extern constexpr Inc einc;
constexpr void vv = 1;
constexpr V3 &r = *(V3*)0;
constinit V civ{};
void g() { constexpr V3 a; }
constexpr V3 un = nosuch;
constexpr auto au = V{};
constexpr auto l = []{ };
