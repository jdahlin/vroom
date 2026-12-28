/* [over.match.class.deduct]/1, [temp.class.spec]: deduced classes and packs of partial specializations */
extern "C" int printf(const char*,...);
template <class... T> struct Tuple {
    static constexpr int n = sizeof...(T);
    int which;
    constexpr Tuple(const T&...) : which(1) {}
    template <class... U> constexpr Tuple(int, const Tuple<U...>&, const T&...) : which(2) {}
};
template <class R, class... A> struct Fn {
    int which;
    Fn(R (*)(A...)) : which(sizeof...(A)) {}
    const char *name() { return __PRETTY_FUNCTION__; }
};
template <class T, int... N> struct Arr {
    Arr(const T (&...a)[N]) {}
    const char *name() { return __PRETTY_FUNCTION__; }
};
template <class... T> struct Overload : T... {
    using T::operator()...;
};
template <class... T> Overload(T...) -> Overload<T...>;
template <class F, class... A> struct Bind {
    F f;
    Bind(F f, A... a) : f(f) {}
    template <class Z> Bind(Z *, F, A&&...) : f() {}
    const char *name() { return __PRETTY_FUNCTION__; }
};
template <class T> struct Holder { T v; explicit(sizeof(T) > 4) Holder(T v) : v(v) {} };
double g(int, char) { return 1; }
int main() {
    Tuple a; Tuple b(1, 2.0, "x"); Tuple c{1}; Tuple d = b; Tuple e(b); Tuple h(1, b);
    printf("%d%d %d%d %d%d %d%d %d%d %d%d\n", a.n,a.which,b.n,b.which,c.n,c.which,d.n,d.which,e.n,e.which,h.n,h.which);
    Fn f(&g); printf("%d %s\n", f.which, f.name());
    int x[3], y[4]; Arr r(x, y); printf("%s\n", r.name());
    Overload o{[](int){return 1;}, [](double){return 2;}}; printf("%d%d\n", o(1), o(1.0));
    int i = 0; Bind k(g, 1, i); printf("%s\n", k.name());
    Holder w(3); Holder z(4.0); printf("%d %g\n", w.v, z.v);
}
