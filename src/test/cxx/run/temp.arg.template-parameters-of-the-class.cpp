// [temp.arg.template]/3, /4: a template template-parameter whose own
// parameters have types that depend on the arguments around it, and
// [temp.param]/17: a pack of them, one for each element of the pack the
// types name.
template <int *> struct OfInt {
    static constexpr int value = 1;
};
template <char *> struct OfChar {
    static constexpr int value = 2;
};
template <auto> struct Any {
    static constexpr int value = 4;
};

template <class... T> struct Each {
    template <template <T *> class... W> static int sum()
    {
        return (0 + ... + W<nullptr>::value) + 10 * sizeof...(W);
    }
    template <template <T *> class... W> struct Count {
        static constexpr int value = sizeof...(W);
    };
};

template <class... T> int by_lambda()
{
    return []<template <T *> class... W>() {
        return (0 + ... + W<nullptr>::value);
    }.template operator()<OfInt, OfChar>();
}

void swallow(...)
{
}
int uses;
template <class... T, class... U> void nested(U... u)
{
    swallow([=] {
        []<T *... v, template <T *> typename... W>(W<v>... wv) {};
        uses += static_cast<int>(sizeof(u));
        return 0;
    }()...);
}

template <class T, template <T> class W> struct Narrow {
    static constexpr int value = 1;
};
template <int> struct Integer {
};

int main()
{
    if (Each<int, char>::sum<OfInt, OfChar>() != 23)
        return 1;
    if (Each<int, char>::sum<OfInt, Any>() != 25)
        return 2;
    if (Each<int, char>::Count<OfInt, OfChar>::value != 2)
        return 3;
    if (by_lambda<int, char>() != 3)
        return 4;
    nested<int>('a', 1, 2);
    if (uses != 9)
        return 5;
    if (Narrow<short, Integer>::value != 1)
        return 6;
    return 0;
}
