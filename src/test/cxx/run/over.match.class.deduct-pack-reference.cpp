/* [over.match.class.deduct]/1: a pack deduced through const S &... */
extern "C" int printf(const char*,...);
template <class... S> struct Ref { int n; constexpr Ref(const S &...s) noexcept : n(sizeof...(s)) {} };
template <class... N> constexpr auto f(const N &...s) { Ref r(s...); return r; }
int main() { printf("%d\n", f(1,2).n); }
