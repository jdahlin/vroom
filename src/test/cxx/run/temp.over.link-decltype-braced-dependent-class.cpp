/* [abi:mangling.expressions]: decltype(X<A, B>{a, b, c...}) in a signature, X dependent (qTokenize) */
template <class T> constexpr T &&fw(T &t) { return static_cast<T &&>(t); }
template <class H, class N> struct R { H h; N n; int s; constexpr R(H h, N n, int s = 0) : h(h), n(n), s(s) {} }; template <class T> struct P { using type = T; }; template <class T> struct P<T&> { using type = T; };template <class T> struct P<const T&> { using type = T; }; template <class T> using PF = typename P<T>::type;
template <class H, class N> using TR = R<PF<H>, PF<N>>;
template <class H, class N, class... F> constexpr auto qT(H &&h, N &&n, F... f) -> decltype(TR<H, N>{fw<H>(h), fw<N>(n), f...}) { return TR<H, N>{fw<H>(h), fw<N>(n), f...}; }
template <class A, class B> int sum(A r, B r2) { return r.h + r.n + r.s + r2.s - 12; }
int main() { int a = 3; auto r = qT(a, 4); auto r2 = qT(a, 4, 5); return sum(r, r2); }
