/* cxx-run-vflags: -fvir-cxx=only */
/* D0: the destructor, then the class's operator delete, sized or not, also
   reached through a thunk */
extern "C" int printf(const char *, ...);
using size = decltype(sizeof 0);

struct A {
    int a = 1;
    virtual ~A()
    {
        printf("~A\n");
    }
    void operator delete(void *p, size n)
    {
        printf("delete A %d\n", static_cast<int>(n));
        ::operator delete(p);
    }
};
struct B {
    virtual ~B()
    {
        printf("~B\n");
    }
};
struct C : A, B {
    long long c[3] = {};
    ~C() override
    {
        printf("~C\n");
    }
};
struct U {
    virtual ~U()
    {
        printf("~U\n");
    }
    void operator delete(void *p)
    {
        printf("delete U\n");
        ::operator delete(p);
    }
};

[[gnu::noinline]] static void drop(A *a, B *b, U *u)
{
    delete a;
    delete b;
    delete u;
}

int main()
{
    drop(new C, new C, new U);
    return 0;
}
