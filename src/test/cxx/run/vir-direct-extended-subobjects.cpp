/* cxx-run-vflags: -fvir-cxx=only */
/* [class.temporary]/6: in the direct VIR builder, a temporary with a
   destructor lives as long as a reference bound to its base, its member or
   a cast of it; one converted to a base for a call ends with the
   full-expression */
static int destroyed;
struct Base {
    int b;
};
struct Derived : Base {
    int d;
    ~Derived() { destroyed++; }
};
struct Holder {
    Base inner;
    ~Holder() { destroyed++; }
};
static int take(const Base &x)
{
    return x.b * 10 + destroyed;
}
static int extended()
{
    const Base &r = Derived{{1}, 2};
    const int &m = Holder{{3}}.inner.b;
    Derived &&c = static_cast<Derived &&>(Derived{{4}, 5});
    if (destroyed != 0)
        return 1;
    return r.b != 1 || m != 3 || c.d != 5;
}
int main()
{
    if (extended() || destroyed != 3)
        return 1;
    destroyed = 0;
    int v = take(Derived{{7}, 8});
    return v != 70 || destroyed != 1;
}
