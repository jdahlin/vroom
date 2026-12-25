/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.type]/1: a parameter whose type is the current instantiation, named
// in the trailing return type of a member template, is of the instantiation's
extern "C" int printf(const char *, ...);
struct Any { template <class T> static int size(T) { return sizeof(T); } };
template <class T> struct Matcher {
    T value;
    struct Table { int (*by_value)(const Matcher &); int (*by_reference)(const Matcher &); };
    template <class E> static auto call(const Matcher &m) -> decltype(E::size(m)) { return E::size(m); }
    template <class E> static auto twice(const Matcher &m) -> decltype(E::twice(m)) { return E::twice(m); }
    template <class E> const Table *table()
    {
        static constexpr Table made = {&call<E>, &twice<E>};
        return &made;
    }
    template <class E> int through_pointer() { int (*p)(const Matcher &) = call<E>; return p(*this); }
    template <class E> int called() { return call<E>(*this); }
    struct Policy {
        static int size(Matcher m) { return m.value + 1; }
        static int twice(const Matcher &m) { return m.value * 2; }
    };
    int all() { return table<Policy>()->by_value(*this) * 100 + table<Policy>()->by_reference(*this); }
};
int main()
{
    Matcher<int> m{20};
    Matcher<char> c{3};
    printf("%d %d\n", m.all(), c.all());
    printf("%d %d %d\n", m.through_pointer<Any>(), c.called<Any>(), m.called<Matcher<int>::Policy>());
}
