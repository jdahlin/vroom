/* cxx-run-flags: -std=c++20 */
// [over.match.class.deduct]/1.1: the implicit guides of constructors that name
// the class template's own parameter pack, with constraints that name the class
// by its injected-class-name.
template <class A, class B> inline constexpr bool same = false;
template <class A> inline constexpr bool same<A, A> = true;

template <class... V> struct Counted {
    explicit Counted(bool, const V &...) {}
    int n = sizeof...(V);
};
template <class A, class... V> struct Leading {
    Leading(A, V...) {}
    template <class U> Leading(U *, A, V...) {}
};
template <class... V> struct Forwarded {
    Forwarded(V &&...) {}
};
template <class... X> int total(const X &...x) { return (0 + ... + x.n); }

template <class T, class U>
concept OneElement = same<T, int> && U::single;
template <class... T> struct Constrained {
    static constexpr bool single = sizeof...(T) == 1;
    Constrained(T...) {}
    template <OneElement<Constrained> U> Constrained(T *..., U &&) {}
    int n = sizeof...(T);
};

int main()
{
    Counted d(true, 1, 'c');
    static_assert(same<decltype(d), Counted<int, char>>);
    static_assert(same<decltype(Counted(true, " (c)")), Counted<char[5]>>);
    static_assert(same<decltype(Counted(true)), Counted<>>);

    Leading e(1, 2.0, 'c');
    static_assert(same<decltype(e), Leading<int, double, char>>);
    int i = 0;
    Leading from_pointer(&i, 'c', 2.0);
    static_assert(same<decltype(from_pointer), Leading<char, double>>);

    Forwarded none;
    static_assert(same<decltype(none), Forwarded<>>);
    Forwarded two(1, 2L);
    static_assert(same<decltype(two), Forwarded<int, long>>);
    Forwarded copy(two);
    static_assert(same<decltype(copy), Forwarded<int, long>>);

    Constrained pair(1, 'c');
    static_assert(same<decltype(pair), Constrained<int, char>>);
    Constrained constrained(&i, 3);
    static_assert(same<decltype(constrained), Constrained<int *, int>>);

    bool c = i;
    auto l = [&](bool q) { return total(Counted(q, " (c)"), Counted(c)); };
    if (l(true) != 1)
        return 1;
    return total(Counted(true, 1, 2), Counted(c, 3)) != 3;
}
