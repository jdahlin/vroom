/* cxx-run-flags: -std=c++20 */
// [temp.dep]/4: "the scope of a dependent base class is not examined during
// unqualified name lookup": CSS in Length is the namespace, not the alias
// its base declares; a qualified name finds the base's
namespace web
{
namespace CSS
{
template <int R, class V> struct Length {
    using Raw = V;
    static constexpr int range = R;
};
} // namespace CSS
namespace style
{
template <class C> struct Numeric;
template <int R, class V> struct Numeric<CSS::Length<R, V>> {
    using CSS = CSS::Length<R, V>;
    V value;
    Numeric(V v) : value(v) {}
};
template <int R, class V> struct Length : Numeric<CSS::Length<R, V>> {
    using Base = Numeric<CSS::Length<R, V>>;
    using Base::Base;
    using Own = typename Base::CSS;
    int range() const
    {
        return CSS::Length<R + 1, V>::range + Own::range;
    }
};
} // namespace style
} // namespace web

typedef double A;
template <class T> struct Dependent {
    typedef char A;
};
template <class T> struct Derived : Dependent<T> {
    A a;
};
struct Plain {
    typedef char A;
};
template <class T> struct FromPlain : Plain {
    A a;
};
// (the bases of a specialization are not dependent)
struct FromDerived : Derived<int> {
    A a;
};
template <class T> struct Outer {
    struct Inner {
        typedef char A;
    };
    // ([temp.dep.type]/9: a nested class of the current instantiation is a
    // dependent type)
    struct Member : Inner {
        A a;
    };
};

int main()
{
    web::style::Length<4, int> l(3);
    if (l.range() != 9 || l.value != 3)
        return 1;
    if (sizeof(Derived<int>::a) != sizeof(double) || sizeof(FromPlain<int>) != 1)
        return 2;
    if (sizeof(FromDerived::a) != 1)
        return 3;
    return sizeof(Outer<int>::Member) != sizeof(double);
}
