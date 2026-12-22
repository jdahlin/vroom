// [temp.variadic]/7: function parameter packs, several of them, not last,
// of the class's and of the template's own parameters, one in an array
// bound the parameter's type is adjusted from ([dcl.fct]/5); [temp.dep.type]
// a specialization of the current instantiation as an argument
template <class... T> struct outer {
    template <class... U> static int both(T... t, U... u)
    {
        return (t + ... + 0) * 10 + (u + ... + 0);
    }
    template <class U> static int before(T... t, U u)
    {
        return (t + ... + 0) * 10 + u;
    }
};
template <class... T, class... U> int specified(int first, T..., U... last)
{
    return first * 100 + sizeof...(T) * 10 + sizeof...(U);
}
template <class... T> int arrays(int (...pack)[sizeof(T)])
{
    return (pack[0] + ... + 0);
}
template <class T> struct holds {
    T *p;
};
template <class T> struct self {
    using held = holds<self>;
    T value;
    int through(held h)
    {
        return h.p->value;
    }
};
template <int... N> int called(int (*f)(int, int))
{
    return f(N...);
}
static int minus(int a, int b)
{
    return a - b;
}
int main()
{
    if (outer<int, int>::both(1, 2, 3, 4, 5) != 42)
        return 1;
    if (outer<int, int>::both(1, 2) != 30 || outer<>::both(3) != 3)
        return 2;
    if (outer<int, int>::before(1, 2, 7) != 37)
        return 3;
    if (specified<>(1, 2, 3) != 102)
        return 4;
    int a[4] = {1}, b[8] = {2};
    if (arrays<int, double>(a, b) != 3)
        return 5;
    self<int> s{6};
    holds<self<int>> h{&s};
    if (s.through(h) != 6)
        return 6;
    if (called<9, 2>(minus) != 7)
        return 7;
    return 0;
}
