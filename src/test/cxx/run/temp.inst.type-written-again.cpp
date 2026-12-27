/* [temp.inst]: a dependent type written more than once in a template is one
   type for one specialization, and another where what it names is another: a
   typedef-name of an inner block, the element of an expansion, an inner
   level's parameter; each lambda-expression has a type of its own, and an
   expression in a type may find a friend defined since */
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
/* (one type of the pattern, substituted again: another closure type) */
template <class T, template <class> class X> int closures_named()
{
    X<T> *a = nullptr;
    X<T> *b = nullptr;
    return same<decltype(a), decltype(b)>::value;
}
template <class T> int next()
{
    static int calls = 0;
    return ++calls;
}
template <class T, template <class> class X> int closures_counted()
{
    int first = next<X<T>>();
    return first * 10 + next<X<T>>();
}
template <int N> struct Sized {
    char held[N];
};
template <int N> struct Tag {
    friend constexpr auto look(Tag<N>);
};
template <int N, class T> struct Put {
    friend constexpr auto look(Tag<N>) { return T{}; }
    static constexpr int v = 1;
};
template <class T, class = decltype(look(T{}))> char (&found(int))[2];
template <class T> char (&found(...))[1];
struct Looks {
    template <class U> using type = Sized<sizeof(found<U>(0))>;
};
template <int N> int size_of(Sized<N> *)
{
    return N;
}
/* (the friend is defined between the second and the third) */
template <class T, int N, class M> int friend_since()
{
    using Z = Tag<N>;
    int n = size_of((typename M::template type<Z> *)0);
    n = n * 10 + size_of((typename M::template type<Z> *)0);
    n = n * 10 + Put<N, T>::v;
    return n * 10 + size_of((typename M::template type<Z> *)0);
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
    if (closures_named<int, Closure>() || closures_counted<int, Closure>() != 11)
        return 4;
    if (friend_since<int, 1, Looks>() != 1112)
        return 5;
    return levels(1) != 2444;
}
