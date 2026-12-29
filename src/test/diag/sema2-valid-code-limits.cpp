/* diag-vxx-flags: -std=c++20 -fsyntax-only */
/* what stays ill-formed beside code that was wrongly rejected:
   [namespace.udir], [temp.param]/14, [expr.prim.lambda.capture]/8,
   [expr.static.cast] */
using namespace nope;
template <class... T> struct A {
    template <class... U, class V> struct B {};
};
int captured()
{
    int n = 3;
    int k = 4;
    auto l = [] { return n; };
    const int c = k;
    auto m = [] { return c; };
    return l() + m();
}
template <bool B> int instantiated(int z)
{
    const int c1 = B ? 100 : z;
    const int c = c1;
    return [] { return c; }();
}
int i = instantiated<true>(1), j = instantiated<false>(1);
struct P {};
struct Q {};
Q *q(P *p)
{
    return static_cast<Q *>(p);
}
