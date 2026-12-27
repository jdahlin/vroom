// [abi:expressions]: a requires-clause of a partial specialization's member
// function: a static data member named through the template-id, its arguments
// of every form (a specialization, packs, values, a template), and the
// partial specialization's own parameters, not the primary template's
template <class T, int N> struct Box {};

template <class N, class... Ks> struct P;
template <int R, class... Ks> struct P<Box<float, R>, Ks...> {
    static constexpr bool has = sizeof...(Ks) > 0;
    static void member() requires(has) {}
    static void own_value() requires(R > 0) {}
    static void own_pack() requires(sizeof...(Ks) > 0) {}
};
template <class R, class... Ks> struct P<R *, Ks...> {
    static constexpr bool has = true;
    static void member() requires(has) {}
};
template <class A, int... B> struct V;
template <class A, int... B> struct V<A *, B...> {
    static constexpr bool has = true;
    static void member() requires(has) {}
};
template <template <class, int> class A, class B> struct U;
template <template <class, int> class A, class B> struct U<A, B *> {
    static constexpr bool has = true;
    static void member() requires(has) {}
};
// (the parameters in another order than the primary template's of the names)
template <class A, int B> struct Q;
template <int B, class A> struct Q<A *, B> {
    static void value() requires(B > 0) {}
    static void type() requires(sizeof(A) > 0) {}
};

// MANGLE: _ZN1PI3BoxIfLi3EEJicEE6memberEvQL_ZNS_IS0_IfXT_EEJDpT0_EE3hasEE
// MANGLE: _ZN1PI3BoxIfLi3EEJicEE8own_packEvQgtsZT0_Li0E
// MANGLE: _ZN1PI3BoxIfLi3EEJicEE9own_valueEvQgtT_Li0E
// MANGLE: _ZN1PIPiJcEE6memberEvQL_ZNS_IPT_JDpT0_EE3hasEE
// MANGLE: _ZN1QIPiLi3EE4typeEvQgtstT0_Li0E
// MANGLE: _ZN1QIPiLi3EE5valueEvQgtT_Li0E
// MANGLE: _ZN1UI3BoxPiE6memberEvQL_ZNS_IT_PT0_E3hasEE
// MANGLE: _ZN1VIPiJLi1ELi2EEE6memberEvQL_ZNS_IPT_JXspT0_EEE3hasEE
void f()
{
    P<Box<float, 3>, int, char>::member();
    P<Box<float, 3>, int, char>::own_value();
    P<Box<float, 3>, int, char>::own_pack();
    P<int *, char>::member();
    V<int *, 1, 2>::member();
    U<Box, int *>::member();
    Q<int *, 3>::value();
    Q<int *, 3>::type();
}
