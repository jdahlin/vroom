/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.expr]/3: a member function of the current instantiation with a
   deduced return type is named dependently in its template: its address
   taken, called, and recursion after the first return */
template <class T> struct Table {
    using Function = T (*)(T);

    static constexpr decltype(auto) invoke(T value) { return value + 1; }

    static constexpr Function apply() { return Function{&invoke}; }
    static constexpr Function qualified() { return &Table::invoke; }
    static constexpr Function plain()
    {
        Function f = invoke;
        return f;
    }

    static constexpr auto entry = apply();

    static auto twice(T value) { return value * 2; }
    static T call(T value) { return twice(value) + Table::twice(value); }

    static auto down(int n)
    {
        if (n == 0)
            return 0;
        return down(n - 1) + 1;
    }

    template <int N> static auto add(T value) { return value + N; }
    static constexpr Function added() { return &add<3>; }
    static auto use()
    {
        auto *p = &twice;
        return p(T(5));
    }
};

template <class T, class U> struct Pick;
template <class T> struct Pick<T, T *> {
    static constexpr auto get(int i) { return i + 7; }
    static constexpr int (*address())(int) { return &get; }
};

auto twelve() { return 12; }

int main()
{
    if (Table<int>::apply()(1) != 2 || Table<int>::entry(2) != 3)
        return 1;
    if (Table<long>::qualified()(1) != 2)
        return 2;
    if (Table<int>::plain()(3) != 4)
        return 3;
    if (Table<int>::call(3) != 12)
        return 4;
    if (Table<int>::down(4) != 4)
        return 5;
    if (Table<int>::added()(1) != 4)
        return 6;
    if (Table<int>::use() != 10)
        return 7;
    if (Pick<int, int *>::address()(1) != 8)
        return 8;
    static_assert(Table<int>::entry(1) == 2);
    int (*p)() = &twelve;
    if (p() != 12)
        return 9;
    return 0;
}
