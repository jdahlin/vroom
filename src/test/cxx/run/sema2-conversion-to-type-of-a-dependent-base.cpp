/* cxx-run-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/20, [expr.type.conv]: Ex(e), of a typedef-name that
   using typename introduces from a dependent base */
struct Sem { struct Ex { int v; constexpr explicit Ex(int i) : v(i) {} }; int e = 0; constexpr void set(Ex x) { e = x.v; } };
template <class T> struct Base : Sem { protected: using typename Sem::Ex; using Sem::set; };
template <class T> struct Impl : Base<T> { using UP = Base<T>; using typename UP::Ex; using UP::set;
  constexpr void put(T b) { UP::set(Ex(static_cast<int>(b))); } };
int main() { Impl<unsigned> i; i.put(4); return i.e - 4; }
