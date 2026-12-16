// [temp.inst]/2: a specialization that is only named is not instantiated, so no
// partial specialization's constraints are judged: Traits<Pair<Outer> *> in
// Outer, whose ++ on the pointer needs Pair<Outer> and so Outer complete
// (libstdc++'s __iterator_traits with nlohmann::ordered_json).
/* cxx-run-flags: -std=c++20 */
template <class T> struct Pair {
    T first;
};
template <class T>
concept Incrementable = requires(T t) { ++t; };

template <class T, class = void> struct Traits {
    static constexpr int kind = 0;
};
template <class T>
    requires Incrementable<T>
struct Traits<T, void> {
    static constexpr int kind = 1;
};
template <> struct Traits<char *, void> {
    static constexpr int kind = 2;
};

struct Derived {};
// the class before :: is needed complete, what the constraint names is not
template <class T> struct Named {
    static constexpr int value = 0;
};
template <class T>
    requires(!__is_base_of(Traits<T>, Derived))
struct Named<T> {
    static constexpr int value = 3;
};

struct Outer {
    static constexpr bool base = __is_base_of(Traits<Pair<Outer> *>, Derived);
    static constexpr int named = Named<Pair<Outer> *>::value;
    using Alias = Traits<Pair<Outer> *>;
    Alias *pointer = nullptr;
    Alias member(Alias);
    int x = 5;
};

int main()
{
    Pair<Outer> p;
    if (p.first.x != 5 || Outer::base || Outer::named != 3)
        return 1;
    if (Outer::Alias::kind != 1 || Traits<Outer>::kind != 0)
        return 2;
    if (Traits<char *>::kind != 2)
        return 3;
    return 0;
}
