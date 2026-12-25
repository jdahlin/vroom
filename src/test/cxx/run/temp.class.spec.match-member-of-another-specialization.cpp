/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.class.spec.match]/1: a member of a specialization that is not the base is not found through it
extern "C" int printf(const char*,...);
namespace a { using c = char; template<class> struct V; int value = 3; template<> struct V<int> { using value = int; }; template<> struct V<char> { int a; }; struct D : V<c> { int f() { int p = 5; return (value)*p; } }; }
namespace b { template<class> struct V; int value = 4; template<class T> struct V<T**> { using value = int; }; template<class T> struct V<T*> { int a; }; struct D : V<char*> { int f() { int p = 5; return (value)*p; } }; }
namespace n { struct K{}; } using n::K;
namespace d { template<class> struct Tr; template<> struct Tr<n::K> { using type = int; template<class T> struct In { T t; }; static int g() { return 8; } }; template<> struct Tr<int> { using type = char; };
 struct D : Tr<K> { type x = 300; In<type> y{type(400)}; int f() { int p = 2; return (type)+p + g(); } }; }
namespace e { enum { P = 4 }; template<class, int> struct V; template<class T> struct V<T *, 1> { using P = int; }; template<class T> struct V<T, 1> { using P = T; };
 struct D : V<char, 1> { int f() { return [](const P &p) { return p + 1; }(6); } }; }
// (a specialization derived from its own template)
namespace r { int size = 1; template<class> struct L; template<> struct L<char> { using end = int; }; template<class T> struct L<T *> : L<T> { using item = T; };
 struct D : L<char **> { int f() { return (size)*4 + missing(3); } static int missing(int x) { return x; } }; }
int main() { printf("%d %d %d %d %d %d %d\n", a::D().f(), b::D().f(), d::D().f(), d::D().x, d::D().y.t, e::D().f(), r::D().f()); }
