/* cxx-run-vflags: -fvir-cxx=only */
/* this-adjusting and virtual thunks: scalar, class in registers and in
   memory, results and parameters */
extern "C" int printf(const char *, ...);

struct Small {
    int a, b;
};
struct Large {
    long v[5];
};

struct A {
    int a = 1;
    virtual void one()
    {
    }
};
struct B {
    int b = 2;
    virtual int sum(int x, double y, Small s, Large l);
    virtual Small small(Small s);
    virtual Large large(long x);
};
struct C : A, B {
    int c = 3;
    int sum(int x, double y, Small s, Large l) override;
    Small small(Small s) override;
    Large large(long x) override;
};
struct V {
    int v = 4;
    virtual int get(int x);
};
struct D : virtual V {
    int d = 5;
    int get(int x) override;
};

int B::sum(int, double, Small, Large)
{
    return 0;
}
Small B::small(Small s)
{
    return s;
}
Large B::large(long)
{
    return {};
}
int C::sum(int x, double y, Small s, Large l)
{
    return a + b + c + x + static_cast<int>(y) + s.a + s.b +
           static_cast<int>(l.v[4]);
}
Small C::small(Small s)
{
    return {s.a + c, s.b + b};
}
Large C::large(long x)
{
    return {{x, a, b, c, x + c}};
}
int V::get(int x)
{
    return x;
}
int D::get(int x)
{
    return x + v + d;
}

[[gnu::noinline]] static void through(B &p, V &q)
{
    printf("%d\n", p.sum(10, 20.0, {30, 40}, {{0, 0, 0, 0, 50}}));
    Small s = p.small({100, 200});
    Large l = p.large(7);
    printf("%d %d %ld %ld %ld\n", s.a, s.b, l.v[0], l.v[3], l.v[4]);
    printf("%d\n", q.get(1000));
}

int main()
{
    C c;
    D d;
    through(c, d);
    return 0;
}
