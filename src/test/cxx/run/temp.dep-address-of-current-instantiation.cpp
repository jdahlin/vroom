/* [temp.dep]/2: `&x` of an object of the current instantiation is dependent:
   the operator& a lookup finds is chosen of the specialization
   (Boost.Phoenix's lazy lists, whose namespace has Boost.Proto's) */
template <bool, class T> struct Enable {
};
template <class T> struct Enable<true, T> {
    typedef typename T::type type;
};
struct Expression {
    int address = 4;
};
struct Made {
    typedef Expression type;
};
template <class T> struct Overloads {
    static const bool value = false;
};
template <class T> struct List {
    int value = 0;
    bool is(const List &other) const
    {
        return this == &other;
    }
};
template <class A>
typename Enable<Overloads<A>::value, Made>::type operator&(A &)
{
    return {};
}
template <class T> struct After {
    bool is(const After &other) const
    {
        return this == &other;
    }
};


/* (the one that is chosen, declared after the template: found by
   argument-dependent lookup) */
struct Other {
    int value = 7;
};
template <class T> struct Term {
    static int taken(Other other)
    {
        return other.value;
    }
    static int taken(const void *)
    {
        return 1;
    }
    int address(const Term &x)
    {
        return taken(&x);
    }
};
template <class T> Other operator&(const Term<T> &)
{
    return {};
}

int main()
{
    List<int> a, b;
    if (!a.is(a) || a.is(b))
        return 1;
    After<int> c, d;
    if (!c.is(c) || c.is(d))
        return 2;
    Term<int> term;
    return term.address(term) != 7;
}
