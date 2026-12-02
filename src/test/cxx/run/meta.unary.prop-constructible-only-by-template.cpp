/* [meta.unary.prop] is_constructible of a class whose only usable
   constructors are templates (pair<const G, int>, G move-only: its defaulted
   copy and move are deleted) from pair<G, int>: true, by the converting
   constructor template (libc++'s unordered_map::insert(P&&) constraint in
   V8's d8.cc) */
template <class T> struct rr { using type = T; };
template <class T> struct rr<T &> { using type = T; };
template <class T> struct rr<T &&> { using type = T; };
template <class T> constexpr T &&fwd(typename rr<T>::type &t) { return static_cast<T &&>(t); }
template <bool B, class T = int> struct ei {};
template <class T> struct ei<true, T> { using type = T; };
template <bool B> using ei_t = typename ei<B>::type;
struct G {
  int v;
  explicit G(int v) : v(v) {}
  G(G &&o) : v(o.v) {}
  G(const G &) = delete;
};
template <class T1, class T2> struct check {
  template <class U1, class U2> static constexpr bool ok() { return __is_constructible(T1, U1) && __is_constructible(T2, U2); }
  template <class U1, class U2> static constexpr bool imp() { return __is_convertible(U1, T1) && __is_convertible(U2, T2); }
};
template <class T1, class T2> struct pair {
  T1 first; T2 second;
  pair(pair const &) = default;
  pair(pair &&) = default;
  template <class U, class V> constexpr pair(U &&u, V &&v) : first(fwd<U>(u)), second(fwd<V>(v)) {}
  template <class U1, class U2, ei_t<check<T1, T2>::template ok<U1 const &, U2 const &>()> = 0>
  constexpr explicit(!check<T1, T2>::template imp<U1 const &, U2 const &>()) pair(pair<U1, U2> const &p) : first(p.first), second(p.second) {}
  template <class U1, class U2, ei_t<check<T1, T2>::template ok<U1, U2>()> = 0>
  constexpr explicit(!check<T1, T2>::template imp<U1, U2>()) pair(pair<U1, U2> &&p) : first(fwd<U1>(p.first)), second(fwd<U2>(p.second)) {}
};
static_assert(__is_constructible(pair<const G, int>, pair<G, int>), "rv");
static_assert(!__is_constructible(pair<const G, int>, const pair<G, int> &), "clv");
static_assert(!__is_constructible(pair<const G, int>, const pair<const G, int> &), "copy");
int main()
{
    pair<G, int> from{G(5), 2};
    pair<const G, int> to(static_cast<pair<G, int> &&>(from));
    return to.first.v + to.second - 7;
}
