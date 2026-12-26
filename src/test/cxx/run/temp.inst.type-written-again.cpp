/* [temp.inst]: a dependent type written more than once in a template is one
   type for one specialization, and another where what it names is another: a
   typedef-name of an inner block, the element of an expansion, an inner
   level's parameter; each lambda-expression has a type of its own */
//% flags -std=c++20
template <class A, class B> struct same {
    static constexpr bool value = false;
};
template <class A> struct same<A, A> {
    static constexpr bool value = true;
};
template <class T> struct Traits {
    using type = T *;
    struct Inner {
        T held[2];
    };
};
template <class T> using Closure = decltype([](T) {});
template <class T> int closures()
{
    Closure<T> *a = nullptr;
    Closure<T> *b = nullptr;
    return same<decltype(a), decltype(b)>::value;
}
template <class T> int again()
{
    typename Traits<T>::type a = nullptr;
    typename Traits<T>::type b = nullptr;
    return same<decltype(a), decltype(b)>::value;
}
template <class T> int blocks()
{
    using X = T;
    int n = sizeof(X);
    {
        using X = typename Traits<T>::Inner;
        n = n * 10 + int(sizeof(X));
    }
    struct Local {
        X x[3];
    };
    n = n * 10 + int(sizeof(X));
    return n * 10 + int(sizeof(Local));
}
template <class... T> int elements()
{
    int n = 0;
    ((n = n * 10 + int(sizeof(typename Traits<T>::Inner))), ...);
    ((n = n * 10 + int(sizeof(T))), ...);
    return n;
}
template <class T> int levels(T)
{
    auto inner = []<class U>(U) {
        return int(sizeof(typename Traits<U>::Inner)) * 10 + int(sizeof(T));
    };
    return inner(char()) * 100 + inner(short());
}
int main()
{
    if (closures<int>() || !again<int>() || !again<char>())
        return 1;
    if (blocks<char>() != 1213 || blocks<short>() != 2426)
        return 2;
    if (elements<char, short>() != 2412)
        return 3;
    return levels(1) != 2444;
}
