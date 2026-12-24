/* cxx-run-flags: -fsema2 */
/* [expr.const]/13: a default argument of a consteval function is in an
   immediate function context; [expr.const]/11: constant destruction;
   [expr.new]/8: the bound of a new T[]{...} in a template;
   [temp.names]/3: a template-id of a dependent name without `template` */
consteval int f()
{
    return 42;
}
consteval auto g()
{
    return f;
}
consteval int h(int (*p)() = g())
{
    return p();
}
static_assert(h() == 42);
struct S {
    static consteval int m(int (*p)() = g())
    {
        return p();
    }
    consteval S(int (*p)() = g()) : n(p())
    {
    }
    int n;
};
template <class T> consteval int t(T, int (*p)() = g())
{
    return p();
}

int destroyed = 0;
struct M {
    int n = 3;
    mutable int kept = 0;
    constexpr ~M()
    {
        if (n != 3)
            __builtin_abort();
    }
};
constexpr M m;

template <class... T> int *list(T... v)
{
    return new int[]{v...};
}
template <class T> T *two()
{
    return new T[]{5, 6};
}

struct X {
    template <class T> operator T *()
    {
        return nullptr;
    }
    template <class T> operator T *() const
    {
        return const_cast<T *>(&value);
    }
    int value = 9;
};

int main()
{
    if (h() != 42 || S::m() != 42 || S().n != 42 || t(1) != 42)
        return 1;
    m.kept = 4;
    if (m.kept != 4)
        return 2;
    int *three = list(1, 2, 3);
    if (three[0] + three[1] * 10 + three[2] * 100 != 321)
        return 3;
    delete[] three;
    int *pair = two<int>();
    if (pair[0] != 5 || pair[1] != 6)
        return 4;
    delete[] pair;
    X x;
    const X c;
    if (x.operator int *() || *c.operator int *() != 9)
        return 5;
    return 0;
}
