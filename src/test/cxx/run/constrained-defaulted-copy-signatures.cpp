/* [special]/6, [over.match.funcs]: a satisfied constrained defaulted copy constructor replaces only the
   unconstrained one of its own signature; X(X&) and X(const X&, int = 0) stay candidates, and a constructor whose
   own constraint is unsatisfied still is a user-declared copy constructor ([class.copy.ctor]/6) */
template <class T> struct X {
    int n;
    X(int i) : n(i) {}
    X(X &o) : n(o.n + 10) {}
    X(const X &o, int extra) : n(o.n + extra) {}
    X(const X &) requires(sizeof(T) > 0) = default;
};
template <class T> struct Y {
    int n;
    Y(int i) : n(i) {}
    Y(Y &&o) : n(o.n + 10) {}
    Y(const Y &&o, int extra) : n(o.n + extra) {}
    Y(Y &&) requires(sizeof(T) > 0) = default;
};
int main()
{
    X<int> a(1);
    X<int> b(a);
    X<int> c(a, 7);
    const X<int> k(5);
    X<int> d(k);
    Y<int> p(1);
    Y<int> q(static_cast<Y<int> &&>(p));
    return b.n == 11 && c.n == 8 && d.n == 5 && q.n == 1 ? 0 : 1;
}
