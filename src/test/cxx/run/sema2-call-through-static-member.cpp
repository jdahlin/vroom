/* [class.static]/1, [expr.ref]/6: a static data member named through an
   object is called as the object it is.  Boost.Hana's equal.to(x) */
struct Add {
    template <class T> constexpr int operator()(T t) const { return t + 1; }
    constexpr int operator()() const { return 3; }
};
int twice(int i) { return 2 * i; }
struct Outer {
    static constexpr Add to{};
    static int (*pointer)(int);
};
int (*Outer::pointer)(int) = twice;
constexpr Outer outer{};

static_assert(outer.to(1) == 2 && outer.to() == 3);

template <class T> int called(T t, T *p)
{
    return t.to(1) + p->to() + t.pointer(5) + outer.to(t.to());
}

int main()
{
    Outer o;
    if (o.to(4) != 5 || (&o)->pointer(4) != 8)
        return 1;
    return called(o, &o) - (2 + 3 + 10 + 4);
}
