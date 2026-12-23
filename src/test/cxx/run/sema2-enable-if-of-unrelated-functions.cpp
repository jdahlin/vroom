/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: enable_if conditions are compared among functions of
   one name: unrelated ones naming the same template are no concern.  An
   implicit conversion in a condition is no part of the mangled name */
namespace checks {
struct View {
    const char *data;
    constexpr View(const char *s, int = 0) : data(s) {}
    constexpr char at(int i) const { return data[i]; }
};
template <int... C> constexpr bool valid(View s)
{
    return s.at(0) == 'a' + sizeof...(C);
}
template <int... C> struct Parsed {
    static int make(const char *f)
        __attribute__((enable_if(checks::valid<C...>(f), "bad")))
    {
        return 1;
    }
};
constexpr bool filled(const View &s)
{
    return s.at(0) != 0;
}
template <int... Args> struct Format {
    int which;
    template <class = void>
    Format(const char *s) __attribute__((enable_if(filled(s), "any")))
        : which(1)
    {
    }
    Format(const char *s)
        __attribute__((enable_if(valid<Args...>(s), "bad format")))
        : which(2)
    {
    }
};
} // namespace checks

int main()
{
    if (checks::Parsed<1>::make("b") != 1)
        return 1;
    checks::Format<1, 2> good("c"), other("x");
    return good.which * 10 + other.which - 21;
}
