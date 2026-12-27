/* [class.access]/8, [temp.param]: a default template-argument names a private member of its class, asked for by a type trait (std::chrono::duration's _S_gcd) */
template <bool B> struct EI {}; template <> struct EI<true> { using type = void; };
class D { static constexpr int g(int m) { return m; } template <int Q, int X = g(Q)> using A = typename EI<X == Q>::type; public: template <int Q> using P = A<Q>; template <class T, class = A<sizeof(T)>> constexpr D(T) {} };
static_assert(__is_constructible(D, int)); static_assert(__is_same(D::P<3>, void));
int main() {}
