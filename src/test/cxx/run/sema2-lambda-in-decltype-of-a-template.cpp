/* cxx-run-flags: -std=c++20 -fsema2 */
/* [expr.prim.lambda], [dcl.type.decltype]: lambda-expressions inside a
   decltype in the body of a template: Abseil asserts so without evaluating */
template <class T> struct Core { T v; };
template <class R, class... P> struct Inv : Core<R> {
    bool b = true;
    bool has() const { return b; }
    R call(R r, P... p) {
        using QT = int;
        if (!__is_const(QT)) {
            static_cast<void>(sizeof(decltype([this]() {
                const_cast<Inv *>(this)->b = false;
                return this->has();
            }()) *));
            (void)static_cast<decltype(([this]() { return this->has(); }()) ? void() : void())>(0);
        }
        using D = decltype([](auto... q) { return (q + ... + 0L); }(p...));
        using N = decltype([r] { return r; }());
        using V = decltype([v = r] { return &v; }());
        decltype([](P... q) { return sizeof...(q); }(p...)) count = sizeof...(P);
        D d = r;
        N n = r;
        V q = &n;
        static_assert(!__is_same(decltype([] { return 0; }), decltype([] { return 0; })));
        return static_cast<R>(d + n + *q + count);
    }
};
template <class T> auto apply(T t)
{
    using U = decltype([](auto x) { return x; }(t));
    U u = t;
    return u;
}
int main()
{
    Inv<int, char, short> i;
    if (i.call(2, 'a', 3) != 8 || !i.b) return 1;
    return apply(4) - 4 + static_cast<int>(apply(2.5) * 2) - 5;
}
