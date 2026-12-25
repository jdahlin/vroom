/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.class.spec.match]/1: a member of a specialization that is not the base is not found through it
extern "C" int printf(const char*,...);
namespace a { using c = char; template<class> struct V; int value = 3; template<> struct V<int> { using value = int; }; template<> struct V<char> { int a; }; struct D : V<c> { int f() { int p = 5; return (value)*p; } }; }
namespace b { template<class> struct V; int value = 4; template<class T> struct V<T**> { using value = int; }; template<class T> struct V<T*> { int a; }; struct D : V<char*> { int f() { int p = 5; return (value)*p; } }; }
namespace n { struct K{}; } using n::K;
namespace d { template<class> struct Tr; template<> struct Tr<n::K> { using type = int; template<class T> struct In { T t; }; static int g() { return 8; } }; template<> struct Tr<int> { using type = char; };
 struct D : Tr<K> { type x = 300; In<type> y{type(400)}; int f() { int p = 2; return (type)+p + g(); } }; }
int main() { printf("%d %d %d %d %d\n", a::D().f(), b::D().f(), d::D().f(), d::D().x, d::D().y.t); }
