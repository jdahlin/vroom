/* cxx-run-flags: -std=c++20 */
/* [temp.deduct.partial]/12: a template parameter used in a non-deduced context alone has no value, so that its
   template is not at least as specialized as the other's; /13: a parameter pack may be without elements */
struct Kind {
    enum Enum { First };
};
template <class T> struct Identity {
    using type = T;
};
template <class... T> struct Count {
    using type = int;
};
template <class Result> struct Resolver {
    template <class T> int resolve(T) { return 1; }
    template <class T>
        requires(sizeof(T) > 100)
    int resolve(T)
    {
        return 2;
    }
    template <class T = Result>
        requires(sizeof(T) > 0)
    int resolve(typename T::Enum)
    {
        return 3;
    }
    int resolve() { return 4; }
};
template <class T> int by_name(T)
{
    return 1;
}
template <class T = Kind> int by_name(typename T::Enum)
{
    return 2;
}
template <class T, int N = 1> int by_bound(T, T (*)[N + 1])
{
    return 1;
}
template <class T, class U> int by_bound(T, U)
{
    return 2;
}
/* deduced from the first parameter */
template <class T> int both(T, typename Identity<T>::type)
{
    return 1;
}
template <class T> int both(T *, typename Identity<T>::type *)
{
    return 2;
}
template <class T, class... U> int pack(T, typename Count<U...>::type)
{
    return 1;
}
template <class T> int pack(T, int)
{
    return 2;
}
int main()
{
    Resolver<Kind> resolver;
    if (resolver.resolve(Kind::First) != 3 || resolver.resolve(1) != 1 || resolver.resolve() != 4)
        return 1;
    if (by_name(Kind::First) != 2 || by_name(1) != 1)
        return 2;
    int two[2];
    if (by_bound(1, &two) != 1)
        return 3;
    if (both(&two[0], &two[1]) != 2)
        return 4;
    if (pack(1, 2) != 2)
        return 5;
    return 0;
}
