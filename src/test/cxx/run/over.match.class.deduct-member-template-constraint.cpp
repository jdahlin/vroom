/* cxx-run-flags: -fsema2 */
/* [over.match.class.deduct]/1: a constructor's constraint that names a member
   template of its class asks the specialization deduced, not the template
   (std::tuple{} of libstdc++) */
template <class... E> struct Tuple {
    int from;
    template <class... U> static consteval bool as_many()
    {
        return sizeof...(E) == sizeof...(U);
    }
    template <class U> static constexpr bool holds()
    {
        return sizeof...(E) == sizeof(U);
    }
    constexpr Tuple() : from(1)
    {
    }
    template <class... U>
        requires(as_many<U...>() && sizeof...(U) != 0)
    constexpr Tuple(U &&...) : from(2)
    {
    }
    constexpr Tuple(char *, E...)
        requires(holds<char>())
    : from(3)
    {
    }
    constexpr Tuple(char *, E...)
        requires(!holds<char>())
    : from(4)
    {
    }
};
template <class E> struct Single {
    int from;
    template <class U> static constexpr bool small()
    {
        return sizeof(E) == sizeof(U);
    }
    constexpr Single(E)
        requires(small<char>())
    : from(1)
    {
    }
    constexpr Single(E, int = 0)
        requires(!small<char>())
    : from(2)
    {
    }
};
char *text = nullptr;
int main()
{
    if (Tuple{}.from != 1 || Tuple<int, int>(1, 2).from != 2)
        return 1;
    if (Tuple(text, 1).from != 3 || Tuple(text, 1, 2).from != 4)
        return 2;
    if (Single('c').from != 1 || Single(1).from != 2)
        return 3;
    return 0;
}
