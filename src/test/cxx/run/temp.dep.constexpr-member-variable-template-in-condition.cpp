// [temp.dep.constexpr]: in a member function of a class template, a
// specialization of a member variable template whose initializer depends on
// the class's parameter is value-dependent though its own arguments are not:
// the condition that names it is decided in each instantiation
// (Boost.OpenMethod's has_option<n2216>).

template <class T, class U> struct Same {
    static constexpr bool value = false;
};
template <class T> struct Same<T, T> {
    static constexpr bool value = true;
};

template <class T> struct Holder {
    template <class Option>
    static constexpr bool has = Same<T, Option>::value;
    template <class Option>
    static constexpr int size = sizeof(T) + sizeof(Option);
    template <class Option> static constexpr bool known = sizeof(Option) == 1;

    static int negated()
    {
        if constexpr (!has<int>)
            return 1;
        else
            return 2;
    }
    static int compared()
    {
        if constexpr (size<char> == 5)
            return 1;
        else
            return 2;
    }
    static int converted()
    {
        if constexpr (!(bool)Holder::template has<int>)
            return 1;
        else
            return 2;
    }
    static int independent()
    {
        if constexpr (!known<char>)
            return 1;
        else
            return 2;
    }
};

int main()
{
    if (Holder<int>::negated() != 2 || Holder<char>::negated() != 1)
        return 1;
    if (Holder<int>::compared() != 1 || Holder<char>::compared() != 2)
        return 2;
    if (Holder<int>::converted() != 2 || Holder<char>::converted() != 1)
        return 3;
    if (Holder<int>::independent() != 2)
        return 4;
    return 0;
}
