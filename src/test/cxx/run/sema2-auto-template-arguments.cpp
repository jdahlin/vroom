/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.param]/6.4 with partial specializations, packs and defaults;
   [temp.arg.nontype]/1 the deduced types; [dcl.type.decltype]/1.2 */
template <auto> struct S { static constexpr int v = 0; };
template <int N> struct S<N> { static constexpr int v = 1; };
template <auto *P> struct S<P> { static constexpr int v = 2; };
template <class C, class T, T C::*M> struct S<M> { static constexpr int v = 3; };
struct Q { int a; void f(); };
int g; void h();
static_assert(S<1>::v == 1); static_assert(S<&g>::v == 2); static_assert(S<h>::v == 2); static_assert(S<&Q::a>::v == 3); static_assert(S<&Q::f>::v == 3);
template <auto... V> struct L {}; template <auto A, auto... R> constexpr int first(L<A, R...>) { return A; }
static_assert(first(L<3, 'c', nullptr>()) == 3);
template <auto A, auto B> constexpr bool same = false; template <auto A> constexpr bool same<A, A> = true;
static_assert(same<1, 1> && !same<1, 1L> && !same<1, 2>);
template <decltype(auto) R> constexpr bool ref = __is_reference(decltype(R));
static_assert(ref<(g)> && !ref<1>);
struct Lit { int x; constexpr bool operator==(const Lit &) const = default; }; template <auto V> constexpr int lit = V.x; static_assert(lit<Lit{4}> == 4);
template <auto V> struct W { template <class T> static constexpr T as = T(V); }; static_assert(W<65>::as<char> == 'A');
template <const auto &V> constexpr int cr = V; constexpr int gg = 9; static_assert(cr<gg> == 9);
template <auto F> struct Call { template <class... A> constexpr auto operator()(A... a) const { return F(a...); } };
constexpr int add(int a, int b) { return a + b; } static_assert(Call<add>()(1, 2) == 3); static_assert(Call<&add>()(1, 2) == 3);
template <auto V = 5> constexpr int def = V; static_assert(def<> == 5);
template <class T, auto V = sizeof(T)> struct D { static constexpr auto v = V; }; static_assert(D<int>::v == 4);
template <auto V> requires (V > 3) constexpr int rq() { return V; } static_assert(rq<4>() == 4);
template <auto V> struct Der : S<V> { using B = S<V>; }; static_assert(Der<1>::B::v == 1);
int main() { return 0; }
