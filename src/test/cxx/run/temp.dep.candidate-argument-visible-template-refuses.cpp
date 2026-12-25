/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.candidate]: get<T>(c) depends on T also where the only get visible takes no type; the friend is found by the
// instantiation
struct A { int a = 1; };
template <class T> T &same(T &t) { return t; }
struct C {
    A v;
    template <class T> friend const T &get(const C &c) { return same<const T>(c.v); }
    template <class T> friend T &get(C &c) { return same<T>(c.v); }
};
struct P {};
template <int I> int get(const P &) { return I; }
template <class T> const T &named(const C &c) { return get<T>(c); }
int main()
{
    C c;
    const C &d = c;
    auto generic = [&]<class T>(const T &) { return get<T>(d).a + get<T>(c).a; };
    return named<A>(c).a + generic(A{}) + get<4>(P{}) - 7;
}
