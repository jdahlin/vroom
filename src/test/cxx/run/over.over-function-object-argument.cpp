/* [over.over]/1: an overload set as the argument of a function object's call operator (qOverload<...>(&C::f)) */
struct Re { int gm(const int &, long, char) const { return 7; } int gm(double, long = 0) const { return 8; } static int st(int) { return 1; } static int st(char) { return 2; } };
template <class... A> struct NC { template <class R, class T> constexpr auto operator()(R (T::*p)(A...)) const noexcept -> decltype(p) { return p; } }; 
template <class... A> struct CO { template <class R, class T> constexpr auto operator()(R (T::*p)(A...) const) const noexcept -> decltype(p) { return p; } };
template <class... A> struct Ov : NC<A...>, CO<A...> { using CO<A...>::operator(); using NC<A...>::operator(); template <class R> constexpr auto operator()(R (*p)(A...)) const noexcept -> decltype(p) { return p; } };
template <class... A> constexpr inline Ov<A...> qo = {};
int main() { Re r; const auto f = qo<const int &, long, char>(&Re::gm); auto g = qo<double, long>(&Re::gm); auto h = qo<int>(&Re::st); return (r.*f)(1, 2, 3) * 100 + (r.*g)(1, 2) * 10 + h(1) - 781; }
