/* [expr.ref]/7, [class.access.base]/6: in a class derived from B1 and B2,
   both derived from A, the implicit member access B1::f(x) converts
   (*this) to B1 first, its naming class, and then to A: A is an ambiguous
   base of the class but not of B1 (LLVM's MirroringOutputBackend calling
   ProxyOutputBackend1::createFileImpl and ProxyOutputBackend2's) */
extern "C" int printf(const char *, ...);

struct Proxy {
    int id;
    Proxy(int id) : id(id) {}
    virtual ~Proxy() {}
    virtual int create(int x) { return x + id; }
    int plain(int x) const { return x * id; }

  protected:
    /* [class.protected]/1: checked against the class of *this */
    int hidden(int x) const { return x - id; }
};
struct Proxy1 : Proxy {
    using Proxy::Proxy;
};
struct Proxy2 : Proxy {
    using Proxy::Proxy;
};

struct Mirror : Proxy1, Proxy2 {
    Mirror() : Proxy1(10), Proxy2(20) {}
    int create(int x) override
    {
        return Proxy1::create(x) * 100 + Proxy2::create(x);
    }
    int both(int x) const { return Proxy1::plain(x) + Proxy2::plain(x); }
    int ids() const { return Proxy1::id * 1000 + Proxy2::id; }
    int differences(int x) const
    {
        return Proxy1::hidden(x) * 100 + Proxy2::hidden(x);
    }
};

int main()
{
    Mirror m;
    Proxy1 &p1 = m;
    Proxy2 &p2 = m;
    printf("%d %d %d %d %d\n", p1.create(1), p2.create(2), m.both(3), m.ids(),
           m.differences(50));
    return 0;
}
