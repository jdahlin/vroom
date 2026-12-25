/* cxx-run-flags: -std=c++20 -fsema2 */
// [dcl.type.auto.deduct]/2: the name of a placeholder's parameter (auto R)
// as the argument of a parameter of class type, in a return type and a
// body: the parameter itself, one with the redeclaration's; the argument is
// converted at the instantiation
struct Range {
    int lo, hi;
};
struct Converted {
    int v;
    constexpr Converted(int x) : v(x) {}
};
constexpr Range all{1, 2};
template <Range R> struct Len {
    int v = R.hi;
};
template <Range R> struct Raw {
    int v;
};
template <Converted C> struct Holder {
    int v = C.v;
};
template <auto R> Len<R> make(const Raw<R> &a);
int early() { return make(Raw<all>{0}).v; }
template <auto R> Len<R> make(const Raw<R> &a) { return {a.v + R.lo}; }
template <auto N> Holder<N> hold(int) { return {}; }
template <auto R> int body(int)
{
    Len<R> x;
    return x.v;
}
int main()
{
    if (early() != 1)
        return 1;
    if (hold<7>(0).v != 7)
        return 2;
    if (hold<Converted(4)>(0).v != 4)
        return 3;
    return body<all>(0) != 2;
}
