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
/* [class.access]: a specialization that the member is not one of; an
   inaccessible virtual base class that its base destroys; a deduction guide of
   a class that is no friend; [dcl.type.elab]; [dcl.fct.def.default]/1 */
template <class T> struct Named {
    int f()
    {
        Named<int> a;
        return a.g();
    }

  private:
    int g()
    {
        return 1;
    }
};
template struct Named<char>;
struct Destroyed {
    ~Destroyed();
};
class Inherits : virtual Destroyed {
};
class Outer : public Inherits {
};
Outer outer;
template <class T> class Holder {
    using type = T;
};
template <class T> struct Guided {
    Guided(T, typename Holder<T>::type);
};
Guided guided(1, 1);
struct Tagged {
    int X;
};
template <class T> void elaborated()
{
    struct T::X x;
}
template void elaborated<Tagged>();
template <class T> struct Defaulted {
    Defaulted(int);
};
template <> Defaulted<int>::Defaulted(int) = default;
