/* an array member in an implicit assignment ([class.copy.assign]/13.2),
   parameters handed on by an inheriting constructor and a closure's
   function pointer, discarded class prvalues, a base of a temporary */
/* cxx-run-vflags: -fvir-cxx=only */
struct Count {
    int n = 0;
    Count &operator=(const Count &o)
    {
        n = o.n + 1;
        return *this;
    }
};
struct Both {
    Count c;
    int a[3];
};
struct P {
    int v;
    P(int x) : v(x)
    {
    }
    P(const P &o) : v(o.v + 100)
    {
    }
};
struct Base {
    int got;
    Base(P p) : got(p.v)
    {
    }
};
struct Derived : Base {
    using Base::Base;
};
struct Empty {
};
struct Tagged : Empty {
    int v;
};
struct Pair {
    int a, b;
};

static int calls;
__attribute__((noinline)) int made()
{
    return ++calls;
}
__attribute__((noinline)) void assign(Both &x, const Both &y)
{
    x = y;
}
__attribute__((noinline)) int base_of(const Empty &)
{
    return 1;
}
__attribute__((noinline)) int temporary_base()
{
    return base_of(Tagged{{}, made()});
}
__attribute__((noinline)) void discarded()
{
    Pair{made(), made()}, Pair{made(), 0};
}

int main()
{
    Both x{}, y{};
    y.c.n = 4;
    y.a[0] = 1;
    y.a[2] = 3;
    assign(x, y);
    if (x.c.n != 5 || x.a[0] != 1 || x.a[2] != 3)
        return 1;
    Derived d(P(5));
    if (d.got != 5)
        return 2;
    int (*f)(P) = [](P p) { return p.v; };
    if (f(P(3)) != 3)
        return 3;
    if (temporary_base() != 1 || calls != 1)
        return 4;
    discarded();
    if (calls != 4)
        return 5;
    return 0;
}
