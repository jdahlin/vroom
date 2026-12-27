/* The exception specification of a lambda-expression in a template depends on
   the template's arguments, and is part of the type its conversion function
   returns ([expr.prim.lambda.closure]/7, [except.spec]/13): QtCore's
   QByteArray::toLong family. */
template <class T> int converted(T)
{
    auto l = [](T x) noexcept(sizeof(T) == 4) { return x; };
    T (*p)(T) = l;
    static_assert(noexcept(l(T())) == (sizeof(T) == 4));
    return int(p(3));
}
template <class T> int generic(T)
{
    auto l = [](auto x) noexcept(sizeof(T) == 4) { return x; };
    int (*p)(int) = l;
    static_assert(noexcept(l(1)) == (sizeof(T) == 4));
    return p(4);
}
template <class T> auto made()
{
    return [](T x) noexcept(sizeof(T) == 4) { return x; };
}
template <class T> struct Holder {
    T held;
    template <class U> Holder(U &&u) : held(static_cast<U &&>(u))
    {
    }
};
template <class T> int through_constructor(T)
{
    auto l = [](T x) noexcept(sizeof(T) == 4) { return x; };
    Holder<T (*)(T)> h(l);
    return int(h.held(6));
}
template <class T> struct Member {
    static constexpr auto l = [](T x) noexcept(sizeof(T) == 4) { return x; };
};
template <class T, class U> constexpr bool same = false;
template <class T> constexpr bool same<T, T> = true;
static_assert(same<decltype(+made<int>()), int (*)(int) noexcept>);
static_assert(same<decltype(+made<char>()), char (*)(char)>);

int main()
{
    if (converted(1) != 3 || converted('a') != 3)
        return 1;
    if (generic(1) != 4 || generic('a') != 4)
        return 2;
    int (*p)(int) noexcept = made<int>();
    char (*q)(char) = made<char>();
    if (p(5) != 5 || q(5) != 5)
        return 3;
    if (through_constructor(1) != 6 || through_constructor(1L) != 6)
        return 4;
    int (*m)(int) noexcept = Member<int>::l;
    return m(0);
}
