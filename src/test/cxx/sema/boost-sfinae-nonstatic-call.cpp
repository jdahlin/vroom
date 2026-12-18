// Boost boost/asio/traits/static_require.hpp:62: Property::value() of a class
// whose value() is not static is a substitution failure ([over.call.func]/3),
// not a refusal.
// EXPECT: pass
template <class T> T declval();
template <class...> using void_t = void;
template <bool B, class T = void> struct en {};
template <class T> struct en<true, T> { using type = T; };
struct P { constexpr int value() const { return 1; } };
template <class T, class = void> struct has_static_value { static constexpr bool v = false; };
template <class T> struct has_static_value<T, typename en<T::value() == 1>::type> { static constexpr bool v = true; };
static_assert(!has_static_value<P>::v, "value() is not static: substitution failure");
struct Q { static constexpr int value() { return 1; } };
static_assert(has_static_value<Q>::v, "static");
int main() {}
