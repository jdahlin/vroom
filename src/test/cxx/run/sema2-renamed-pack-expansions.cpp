/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.variadic]/5: a member alias template expanding its class's pack with
// its own, named in a template with a pack of that template's: one expansion
// still, expanded when the arguments are known
template <class... C> struct And {
    static constexpr int value = sizeof...(C);
};
template <class T, class U> struct pair_of {
};
template <class... Types> struct TC {
    template <class... U> using each = And<pair_of<Types, U>...>;
    template <class... U> static constexpr int count()
    {
        return each<U...>::value;
    }
    template <class... U> static constexpr int of_two()
    {
        return And<each<U...>, each<U...>>::value;
    }
};
static_assert(TC<int, long>::count<char, short>() == 2);

int main()
{
    if (TC<int, long, char>::count<char, short, int>() != 3)
        return 1;
    return TC<int, long>::of_two<char, short>() == 2 ? 0 : 2;
}
