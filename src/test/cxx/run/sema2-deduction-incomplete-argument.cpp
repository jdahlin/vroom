/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2, [temp.deduct.call]/4.3: deducing the arguments of the template that the argument's class is a specialization of asks for no base class, and instantiates nothing; a base class is found all the same */
template <class T> struct Bad {
    typename T::none x;
};
template <class T> Bad<T> &make();
struct Call {
    template <class T> char operator()(const Bad<T> &);
};
static_assert(sizeof(Call()(make<long>())) == 1);
template <class T> Bad<T> *pointer();
struct Pointer {
    template <class T> char operator()(Bad<T> *);
};
static_assert(sizeof(Pointer()(pointer<int>())) == 1);
struct Pack {
    template <class... T> char operator()(const Bad<T> &...);
};
static_assert(sizeof(Pack()(make<int>(), make<char>())) == 1);
struct Any {
    template <template <class> class X, class T> char operator()(X<T> &);
};
static_assert(sizeof(Any()(make<int>())) == 1);
struct Whole {
    template <class T> char operator()(T &);
};
static_assert(sizeof(Whole()(make<int>())) == 1);
struct Plain {
    char operator()(Bad<int> &);
};
static_assert(sizeof(Plain()(make<int>())) == 1);

template <class T, class U> struct Pair {
    int v = 1;
};
template <class T> struct Derived : Pair<T, T> {};
template <> struct Pair<int, char> : Pair<int, int> {
    int w = 2;
};
template <class T> int same(const Pair<T, T> &p) { return p.v; }
template <class T> int by_pointer(const Pair<T, T> *p) { return p->v; }
template <class... T> int each(const Pair<T, T> &...p) { return (p.v + ...); }
template <template <class, class> class X, class T> int any(const X<T, T> &p) {
    return p.v;
}
extern Pair<int, char> mixed;
extern Derived<long> derived;
int main() {
    if (same(mixed) != 1 || same(derived) != 1)
        return 1;
    if (by_pointer(&mixed) != 1 || by_pointer(&derived) != 1)
        return 2;
    if (each(mixed, derived) != 2 || any(mixed) != 1)
        return 3;
    return 0;
}
Pair<int, char> mixed;
Derived<long> derived;
