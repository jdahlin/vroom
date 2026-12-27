/* [temp.variadic]/5: an expansion of packs of a class template and of its
   member template, in the member's return type (Boost.HOF's combine) */
template <class...> struct List {
};
template <class T, class U> struct Pair {
};
template <int...> struct Sequence {
};
struct Twice {
    int operator()(int x) const
    {
        return x * 2;
    }
};
struct Next {
    int operator()(int x) const
    {
        return x + 1;
    }
};
int joined(int a, int b)
{
    return a * 10 + b;
}

template <class S, class... G> struct Combine;
template <int... N, class... G> struct Combine<Sequence<N...>, G...> {
    template <class... T>
    auto call(T... x) const -> decltype(joined(G()(x + N)...))
    {
        return joined(G()(x + N)...);
    }
    template <class... T> long call(T *...) const
    {
        return -1;
    }
    template <class... T> List<Pair<G, T>...> pairs(T...) const
    {
        return {};
    }
};

int main()
{
    Combine<Sequence<1, 2>, Twice, Next> combined;
    if (combined.call(1, 2) != 45)
        return 1;
    int a = 0;
    if (combined.call(&a, &a) != -1)
        return 2;
    List<Pair<Twice, char>, Pair<Next, long>> pairs = combined.pairs('a', 1L);
    (void)pairs;
    return 0;
}
