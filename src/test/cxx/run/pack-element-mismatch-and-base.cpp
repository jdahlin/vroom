// [temp.deduct.call]: a function parameter pack element that does not deduce
// removes the template from the candidates, and one deduces from a base of
// its argument's class (/4.3).
template <class T> struct V {};
template <class T> struct Vec {};
struct Any {};
struct Derived : V<int> {};

struct A {
    template <class... Ts> int make(V<Ts>...) { return sizeof...(Ts); }
    int make(Vec<V<Any>>) { return 10; }
};

int main()
{
    A a;
    if (a.make(Vec<V<Any>>()) != 10)
        return 1;
    if (a.make(V<char>(), Derived()) != 2)
        return 2;
    return a.make(Derived()) == 1 ? 0 : 3;
}
