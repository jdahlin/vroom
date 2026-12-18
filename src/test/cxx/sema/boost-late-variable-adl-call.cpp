// Boost boost/asio/traits/require_free.hpp:57: require(declval<T>(), ...) of
// dependent arguments, where a variable named require is declared after the
// template: the template's lookup does not see it, argument-dependent
// lookup decides at the instantiation ([temp.dep.candidate]).
// EXPECT: pass
template <class T> T declval();
template <class...> using void_t = void;
namespace n {
namespace detail {
template <class T, class P, class = void> struct tr { static constexpr bool v = false; };
template <class T, class P> struct tr<T, P, void_t<decltype(require(declval<T>(), declval<P>()))>> { static constexpr bool v = true; };
}
}
namespace n { struct impl { template <class T, class P> int operator()(T, P) const { return 0; } }; constexpr impl require; }
struct S {}; struct Q {};
static_assert(!n::detail::tr<S, Q>::v, "no ADL candidate");
struct S2 {}; S2 require(S2, Q);
static_assert(n::detail::tr<S2, Q>::v, "adl");
int main() {}
