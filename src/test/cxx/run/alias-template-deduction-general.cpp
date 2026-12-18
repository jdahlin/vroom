/* cxx-run-flags: -std=c++20 */
/* [over.match.class.deduct]/3: the guides of an alias template whose
   defining-type-id is a template-id with arguments other than the alias's
   own parameters; the alias's parameters are deduced from the class's. */
template <class T, T V>
struct A {
    T value;
    A(T t) : value(t) {}
};
template <class T>
using AA = A<T, T{}>;

template <class T, class U>
struct P {
    T first;
    U second;
    P(T t, U u) : first(t), second(u) {}
};
template <class T>
using Same = P<T, T>;
template <class T>
using WithInt = P<T, int>;

int main()
{
    AA a{7};
    static_assert(__is_same(decltype(a), A<int, 0>));
    WithInt w{2.5, 3};
    static_assert(__is_same(decltype(w), P<double, int>));
    Same s{1, 2};
    static_assert(__is_same(decltype(s), P<int, int>));
    return a.value + w.second + s.first - 11;
}
