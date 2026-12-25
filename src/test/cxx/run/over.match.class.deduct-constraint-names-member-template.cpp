/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-xfail: TODO.md R24-86, the old analysis has no deduction of this class from this constructor */
/* [over.match.class.deduct]/1: a constructor template's constraint that calls a member function
   template of its class, which has a parameter pack: the member is that of the class the guide's
   arguments make, and is evaluated (libstdc++'s std::tuple(1, 2)) */
template <class... E> struct Tuple {
    int from = 0;
    template <class... U> static consteval bool same_count()
    {
        return sizeof...(E) == sizeof...(U);
    }
    template <class U> static constexpr bool yes() { return sizeof...(E) == 0 && sizeof(U) == 1; }
    constexpr Tuple(const E &...) : from(1) {}
    template <class... U>
        requires(same_count<U...>())
    constexpr Tuple(U &&...) : from(2)
    {
    }
    template <class U>
        requires(yes<char>())
    constexpr Tuple(U, char *) : from(3)
    {
    }
};
template <class... U> Tuple(U...) -> Tuple<U...>;

template <class... E> struct Plain {
    int from = 1;
    template <class U> static constexpr bool yes() { return sizeof...(E) == 0 && sizeof(U) == 1; }
    template <class U>
        requires(yes<U>())
    constexpr Plain(U, char *) : from(2)
    {
    }
};

int main()
{
    auto two = Tuple(1, 2);
    static_assert(__is_same(decltype(two), Tuple<int, int>));
    if (two.from != 2)
        return 1;
    const int i = 3;
    auto one = Tuple(i);
    static_assert(__is_same(decltype(one), Tuple<int>));
    if (one.from != 1)
        return 2;
    auto plain = Plain('a', nullptr);
    static_assert(__is_same(decltype(plain), Plain<>));
    return plain.from - 2;
}
