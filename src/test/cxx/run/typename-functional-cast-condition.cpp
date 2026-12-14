// [expr.type.conv]/1: typename T::U{} in a condition is a functional cast, not
// the start of a declaration (libstdc++'s operator+ of basic_string tests
// `if constexpr (typename _Alloc_traits::is_always_equal{})`).
struct Yes {
    constexpr operator bool() const { return true; }
};
struct No {
    constexpr operator bool() const { return false; }
};
struct Traits {
    using yes = Yes;
    using no = No;
};

template <typename A> int choose()
{
    int r = 0;
    if constexpr (typename A::yes{})
        r += 1;
    else
        r += 100;
    if (typename A::no())
        r += 100;
    else
        r += 10;
    return r;
}

int main()
{
    return choose<Traits>() != 11;
}
