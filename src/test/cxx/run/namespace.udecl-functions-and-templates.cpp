/* cxx-run-flags: -std=c++20 -fsema2 */
// [namespace.udecl]/1, [temp.mem]/2: using-declarations of several bases'
// call operators, functions and function templates in any order, make one
// overload set (WTF's Visitor of ordinary and generic lambdas)
template <class A, class... B> struct V : V<A>, V<B...> {
    V(A a, B... b) : V<A>(a), V<B...>(b...) {}
    using V<A>::operator();
    using V<B...>::operator();
};
template <class A> struct V<A> : A { V(A a) : A(a) {} using A::operator(); };
template <class... F> V<F...> make(F... f) { return V<F...>(f...); }
struct P {};
int main() {
    auto t = [](const auto &) { return 9; };
    auto i = [](int x) { return x; };
    auto l = [](long x) { return (int)x + 1; };
    auto p = [](P *) { return 5; };
    auto n = [](decltype(nullptr)) { return 6; };
    int r = 0;
    { auto v = make(i, l, p); r += v(1) - 1 + v(2l) - 3 + v((P *)0) - 5; }
    { auto v = make(i, t); r += v(1) - 1 + v(2.0) - 9; }
    { auto v = make(t, i); r += v(1) - 1 + v(2.0) - 9; }
    { auto v = make(i, l, t); r += v(1) - 1 + v(2l) - 3 + v(2.0) - 9; }
    { auto v = make(t, i, l); r += v(1) - 1 + v(2l) - 3 + v(2.0) - 9; }
    { auto v = make(i, t, l); r += v(1) - 1 + v(2l) - 3 + v(2.0) - 9; }
    { auto v = make(i, t, l, [](const auto *) { return 11; }, n); r += v(1) - 1 + v(2l) - 3 + v(2.0) - 9 + v("x") - 11 + v(nullptr) - 6; }
    return r;
}
