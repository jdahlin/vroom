/* [abi:mangle.template-param]: a member template's own non-type parameter
   in an expression of its signature is T_, not the TL0__ of a constraint */
template <bool B, class T, class F> struct cond { using type = T; };
template <class T, class F> struct cond<false, T, F> { using type = F; };
template <class T, int D = 0> using Pref = typename cond<!static_cast<bool>(D), T, char>::type;
template <int N> struct A { int v; };
template <class T> struct set {
    template <int D = 0> int insert(Pref<T, D> v) { return v; }
    template <int D = 0> int direct(typename cond<!static_cast<bool>(D), T, char>::type v) { return v; }
    template <int D> A<D + 1> plus() { return {D}; }
    template <int D> decltype(D + 1) dt() { return D; }
    template <class U, int D> Pref<U, D + 1> two(U u) { return u; }
};
int main() { set<int> s; return s.insert(1) != 1 || s.direct(2) != 2 || s.plus<3>().v != 3 || s.dt<4>() != 4 || s.two<int, 0>(5) != 5; }
