/* [temp.names]/4: after a dependent nested-name-specifier `value <` is
   less-than without the keyword template, though a class template `value` is
   declared.  Boost.Graph's isomorphism, Boost.Spirit */
template <class T> struct value {
};
struct Other {
    template <class T> struct value {
    };
};
template <class T> struct Rank {
    static const int value = sizeof(T);
};
template <bool, class A, class B> struct Select {
    typedef A type;
};
template <class A, class B> struct Select<false, A, B> {
    typedef B type;
};
template <class A, class B> struct Higher {
    typedef
        typename Select<Rank<A>::value<Rank<B>::value, B, A>::type type;
};

int main()
{
    if (sizeof(Higher<char, int>::type) != sizeof(int))
        return 1;
    if (sizeof(Higher<int, char>::type) != sizeof(int))
        return 2;
    return 0;
}
