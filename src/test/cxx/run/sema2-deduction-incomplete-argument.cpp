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

template <class T, class U> struct Pair {
    int v = 1;
};
template <class T> struct Derived : Pair<T, T> {};
template <> struct Pair<int, char> : Pair<int, int> {
    int w = 2;
};
template <class T> int same(const Pair<T, T> &p) { return p.v; }
extern Pair<int, char> mixed;
extern Derived<long> derived;
int main() {
    if (same(mixed) != 1 || same(derived) != 1)
        return 1;
    return 0;
}
Pair<int, char> mixed;
Derived<long> derived;
