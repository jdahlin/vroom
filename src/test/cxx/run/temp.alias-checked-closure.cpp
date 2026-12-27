/* [temp.alias]/2, [expr.prim.lambda.closure]/1: the type an alias template
   names is also substituted to see that it is valid; no closure type made for
   that is the one of a lambda-expression used afterwards, nor has its name,
   and those of another function's body, instantiated by it, are its own */
//% flags -std=c++20
template <class T> using One = decltype([](T) { return 1; });
template <class T> using Twenty = decltype([](T) { return 20; });
template <class T> int with_written()
{
    using A = One<T>;
    auto written = [](T) { return 300; };
    return written(T()) + A()(T());
}
template <class T> int two_aliases()
{
    using A = One<T>;
    using B = Twenty<T>;
    return A()(T()) + B()(T());
}
template <class T> auto make()
{
    auto a = [](T) { return 1; };
    auto b = [](T) { return 2; };
    struct Both {
        decltype(a) first;
        decltype(b) second;
    };
    return Both{a, b};
}
template <class T> using Made = decltype(make<T>());
template <class T> using MadeOfPointer = Made<T *>;
template <class T> int first()
{
    MadeOfPointer<T> made = make<T *>();
    return made.first(nullptr);
}
template <class T> int second()
{
    MadeOfPointer<T> made = make<T *>();
    return made.second(nullptr);
}
int main()
{
    if (with_written<int>() != 301 || two_aliases<int>() != 21)
        return 1;
    return first<int>() != 1 || second<int>() != 2;
}
