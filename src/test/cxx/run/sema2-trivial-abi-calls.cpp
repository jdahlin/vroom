/* cxx-run-requires: os!=windows */
/* (trivial_abi for Microsoft's ABI is refused) */
/* [ext:gnu_attributes] trivial_abi, sema2: an object with a destructor passed
   and returned by its bytes, which the function called destroys: named and
   unnamed parameters, a class that holds one, default arguments, virtual
   calls, pointers, placement arguments and a constructor's. */
extern "C" int printf(const char *, ...);
struct [[clang::trivial_abi]] Owner {
    int *p;
    explicit Owner(int v) : p(new int(v))
    {
        printf("make %d\n", v);
    }
    Owner(Owner &&o) : p(o.p)
    {
        printf("move %d\n", *p);
        o.p = 0;
    }
    Owner(const Owner &o) : p(new int(*o.p + 1))
    {
        printf("copy %d\n", *p);
    }
    ~Owner()
    {
        if (p)
            printf("end %d\n", *p);
        else
            printf("end\n");
        delete p;
    }
};
struct Holder {
    Owner a;
    int b;
};
struct __attribute__((trivial_abi)) Large {
    long v[5];
    ~Large()
    {
        printf("large %ld\n", v[0]);
    }
};
struct Log {
    const char *n;
    ~Log()
    {
        printf("~%s\n", n);
    }
};
[[gnu::noinline]] int take(Owner o, Owner)
{
    Log l{"local"};
    printf("in take %d\n", *o.p);
    return *o.p;
}
[[gnu::noinline]] int hold(Holder h)
{
    printf("in hold %d %d\n", *h.a.p, h.b);
    return h.b;
}
[[gnu::noinline]] long large(Large l, int)
{
    return l.v[0]++;
}
[[gnu::noinline]] Owner give(int v)
{
    Log l{"give"};
    Owner o(v);
    printf("given\n");
    return o;
}
[[gnu::noinline]] Owner either(bool b)
{
    Owner x(10), y(20);
    if (b)
        return x;
    return y;
}
[[gnu::noinline]] Holder make(int v)
{
    return {Owner(v), v};
}
struct Base {
    virtual int f(Owner o) = 0;
    virtual ~Base()
    {
    }
};
struct Pad {
    virtual void g()
    {
    }
    int x;
};
struct Derived : Pad, Base {
    int f(Owner o) override
    {
        printf("virtual %d\n", *o.p);
        return 1;
    }
    Owner m;
    Derived(Owner o) : m(static_cast<Owner &&>(o))
    {
    }
};
struct Default {
    int v;
    Default(Owner o = Owner(77)) : v(*o.p)
    {
    }
};
alignas(16) char buffer[64];
void *operator new(decltype(sizeof 0), Owner o)
{
    printf("place %d\n", *o.p);
    return buffer;
}
int main()
{
    take(Owner(1), Owner(2));
    printf("--\n");
    Owner a(5);
    take(a, static_cast<Owner &&>(a));
    printf("--\n");
    hold(make(3));
    Holder h = make(4);
    hold(h);
    printf("--\n");
    printf("%ld\n", large(Large{{9}}, 1));
    Owner g = give(6);
    either(true);
    either(false);
    printf("--\n");
    int (*fp)(Owner, Owner) = take;
    fp(Owner(30), give(31));
    {
        Derived d(Owner(8));
        Base &b = d;
        b.f(Owner(40));
    }
    printf("--\n");
    Default def;
    {
        Derived i(Owner(60));
    }
    auto lambda = [](Owner o) { return *o.p; };
    printf("lambda %d %d\n", lambda(Owner(50)), take(Owner(51), Owner(52)));
    new (Owner(70)) int(5);
    printf("cond %d\n",
           def.v == 77 ? take(Owner(71), Owner(72)) : hold(make(73)));
    printf("done\n");
}
