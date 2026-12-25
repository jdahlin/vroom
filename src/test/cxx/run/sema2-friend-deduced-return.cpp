/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend]/1, [dcl.spec.auto]: friend functions of a class template
   with a deduced return type, one for each specialization: defined in the
   template, or declared there and defined in the namespace, before or after
   the class is complete ([namespace.memdef]/3) */
template <class T> concept Small = sizeof(T) <= 4;

template <class T> struct Defined {
    T v;
    int before() const
    {
        return get(*this) + 1;
    }
    friend auto get(Defined s)
    {
        return s.v;
    }
    friend decltype(auto) ref(Defined &s)
    {
        return (s.v);
    }
    friend Small auto small(const Defined &s)
    {
        return s.v;
    }
    friend constexpr auto twice(Defined s)
    {
        return s.v * 2;
    }
    static constexpr int folded()
    {
        return twice(Defined{5});
    }
    int after() const
    {
        return get(*this) + 2;
    }
};
static_assert(Defined<int>::folded() == 10);

template <class T> struct Declared {
    friend auto first(Declared);
    friend decltype(auto) named(Declared);
    friend Small auto constrained(Declared);
    template <class U> friend auto generic(Declared, U);
};
int object = 2;
/* (the class is instantiated by this definition's parameter) */
auto first(Declared<int>)
{
    return 1;
}
decltype(auto) named(Declared<int>)
{
    return (object);
}
Small auto constrained(Declared<int>)
{
    return 3;
}
template <class U> auto generic(Declared<int>, U u)
{
    return u;
}

/* one instantiated before the namespace declares the function */
template <class T> struct Late {
    friend auto late(Late);
};
Late<int> made;
auto late(Late<int>)
{
    return 7;
}
/* ... and after it */
template <class T> struct Early {
    friend int early(Early);
};
struct Tag {};
int early(Early<Tag>);
Early<Tag> instantiated;
int early(Early<Tag>)
{
    return 8;
}

int main()
{
    Defined<int> i;
    Defined<short> s;
    i.v = 2;
    s.v = 3;
    if (get(i) != 2 || get(s) != 3 || sizeof(get(s)) != sizeof(short))
        return 1;
    ref(i) += 1;
    if (small(i) != 3 || i.before() != 4 || i.after() != 5)
        return 2;
    Declared<int> d;
    named(d) += 1;
    if (first(d) != 1 || object != 3 || constrained(d) != 3 ||
        generic(d, 4) != 4)
        return 3;
    if (late(made) != 7 || early(instantiated) != 8)
        return 4;
    return 0;
}
