/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/1.3, [over.match.best]/2.4: a deduction guide with
// no template-head is a non-template function among the candidates, better than
// a guide template (or an implicit guide) whose conversions are the same.
struct X {
    X(int v) : v_(v) {}
    X(const X &) = default;
    int v_;
};
template <class T>
struct Foo {
    T t;
    Foo(T t) : t(t) {}
};
template <class T>
Foo(T) -> Foo<float>;
Foo(int) -> Foo<X>;
template <class T>
using AFoo = Foo<T>;

int main()
{
    int bad = 0;
    int i = 7;
    Foo f(i);
    if (!__is_same(decltype(f.t), X))
        bad |= 1;
    if (f.t.v_ != 7)
        bad |= 2;
    Foo g(1.5);
    if (!__is_same(decltype(g.t), float))
        bad |= 4;
    AFoo a(i);
    if (!__is_same(decltype(a.t), X))
        bad |= 8;
    return bad;
}
