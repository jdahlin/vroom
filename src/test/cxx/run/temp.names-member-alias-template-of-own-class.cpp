/* [temp.names]/3, [temp.arg]/2: a member alias template of its own class
   template, named in a template argument through a namespace: the < after it
   opens a template-argument-list (Boost.Core's rebind_traits) */
namespace library {
template <class T> struct Traits {
    using value_type = T;
    template <class U> using rebind = Traits<U>;
};
} // namespace library

template <class T, class U> struct Same {
    static constexpr int value = 0;
};
template <class T> struct Same<T, T> {
    static constexpr int value = 1;
};
template <class T> static int value(T)
{
    return T::value;
}

int main()
{
    if (value(Same<char, library::Traits<int>::rebind<char>::value_type>()) !=
        1)
        return 1;
    return sizeof(Same<library::Traits<int>::rebind<long>::value_type, int>) !=
           1;
}
