/* [dcl.type.class.deduct]/1: C x; deduced from the default constructor */
extern "C" int printf(const char*,...);
template <class... S> struct Ref { int n; constexpr Ref(const S &...s) noexcept : n(sizeof...(s)) {} };
template <class... N> constexpr auto f(const N &...s) { return Ref(s...); }
template <class... N> constexpr auto g(const N &...s) { return Ref{s...}; }
int main() { printf("%d %d\n", f(1,2).n, g(3,4,5).n); }
