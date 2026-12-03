/* cxx-run-flags: -std=c++20 */
// [expr.prim.lambda.capture]/7, [over.ics.list]: a member named in a braced
// list that is an argument of a constructor call inside a lambda is first
// analysed as an unevaluated trial of the conversion sequence of the copy
// and move constructors (llvm's SymbolMap({{Foo, FooSym}})); the trial
// captures nothing, the evaluated analysis then captures this.
namespace std {
template <class E> class initializer_list {
    const E *b;
    decltype(sizeof 0) n;

public:
    initializer_list() : b(0), n(0) {}
    const E *begin() const { return b; }
    decltype(sizeof 0) size() const { return n; }
};
template <class T> struct remove_reference {
    typedef T type;
};
template <class T> struct remove_reference<T &> {
    typedef T type;
};
template <class T>
constexpr T &&forward(typename remove_reference<T>::type &t)
{
    return static_cast<T &&>(t);
}
template <class A, class B> struct pair {
    A first;
    B second;
    constexpr pair(const A &a, const B &b) : first(a), second(b) {}
    template <class U1, class U2>
    constexpr pair(U1 &&a, U2 &&b) : first(forward<U1>(a)), second(forward<U2>(b))
    {
    }
};
} // namespace std

struct Name {
    int id;
    Name(int i = 0) : id(i) {}
};
struct Flags {
    int bits;
    Flags(int b = 0) : bits(b) {}
};
template <class K, class V> struct Pair : std::pair<K, V> {
    using std::pair<K, V>::pair;
};
template <class K, class V> struct DenseMap {
    typedef Pair<K, V> value_type;
    int total = 0;
    DenseMap() {}
    DenseMap(const DenseMap &o) : total(o.total) {}
    DenseMap(DenseMap &&o) : total(o.total) {}
    DenseMap(unsigned n) : total(static_cast<int>(n)) {}
    DenseMap(std::initializer_list<value_type> l) : total(static_cast<int>(l.size())) {}
    template <class It> DenseMap(const It &a, const It &b) : total(1) {}
};
typedef DenseMap<Name, Flags> FlagsMap;
struct Resp {
    int define(FlagsMap m) { return m.total; }
};
template <class T> T check(T v)
{
    return v;
}
template <class F> int callit(F f)
{
    Resp r;
    return f(r);
}
struct Fixture {
    Name Foo{7};
    Name Bar{5};
    Flags FooF{1};
    Flags BarF{2};
    int run()
    {
        return callit([&](Resp &r) {
            return check(r.define(FlagsMap({{Foo, FooF}, {Bar, BarF}})));
        });
    }
};

int main()
{
    Fixture f;
    return f.run() == 1 ? 0 : 1;
}
