// [over.match.class.deduct]/1.2, [temp.func.order]: a lone argument of the
// template's own specialization beside a guide taking a pack by value
// (libc++'s tuple(T...) -> tuple<T...>): with one argument the pack is T, and
// the copy deduction candidate is the more specialized (LLVM's
// std::tuple Data = std::make_tuple(&Device, &Binary))
template <class... Ts> struct Tup;
template <> struct Tup<> {
    Tup() {}
};
template <class T, class... Ts> struct Tup<T, Ts...> {
    T first;
    Tup(T f, Ts...) : first(f) {}
};
template <class... Ts> Tup(Ts...) -> Tup<Ts...>;

template <class A, class B> struct Pair {
    A a;
    B b;
};
template <class A, class B> Tup(Pair<A, B>) -> Tup<A, B>;

static Tup<int, long> make()
{
    return Tup<int, long>(7, 0L);
}

int main()
{
    Tup<int, long> t = make();
    Tup d = Tup(t);
    Tup e = make();
    static_assert(__is_same(decltype(d), Tup<int, long>), "");
    static_assert(__is_same(decltype(e), Tup<int, long>), "");
    if (d.first != 7 || e.first != 7)
        return 1;
    return 0;
}
