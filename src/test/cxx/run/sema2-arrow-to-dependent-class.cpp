/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/5: x->m whose operator-> gives a pointer to a dependent class is dependent */
template <class A, class B> struct Pair {
    A first;
    B second;
};
template <class K, class V> struct Map {
    using value_type = Pair<K, V>;
    struct iterator {
        using value_type = Map::value_type;
        using pointer = const value_type *;
        pointer p;
        pointer operator->() const { return p; }
    };
    value_type entries[2];
    iterator at(int i) const { return {&entries[i]}; }
    template <class F> bool includes(const Map &other, const F &same) const
    {
        iterator a = at(0), b = other.at(0);
        auto less = [&](auto &&x) { return a->first < x; };
        return less(b->first + 1) && same(a->second, b->second);
    }
    bool ordered() const { return at(0)->first < at(1)->first; }
};
int main()
{
    Map<int, long> m{{{1, 2}, {3, 4}}};
    return !(m.ordered() && m.includes(m, [](long a, long b) { return a == b; }));
}
