//% flags -fexceptions
/* [except.ctor], [except.handle], [expr.new]/28: what is destroyed, and in
   which order, when an exception leaves constructors, destructors, handlers,
   function-try-blocks, conditional operands and arrays under construction */
extern "C" int putchar(int);
static void number(int n)
{
    if (n < 0) {
        putchar('-');
        n = -n;
    }
    if (n >= 10)
        number(n / 10);
    putchar('0' + n % 10);
}
static void P(const char *f, int a = 0, int b = 0)
{
    for (; *f; f++) {
        if (*f == '%') {
            number(a);
            a = b;
            f++;
        } else {
            putchar(*f);
        }
    }
}
struct A {
    int n;
    A(int n) : n(n)
    {
        P("A%d\n", n);
    }
    A(const A &o) : n(o.n + 100)
    {
        P("copy%d\n", n);
    }
    ~A()
    {
        P("~A%d\n", n);
    }
};
struct Bad {
    ~Bad() noexcept(false)
    {
        P("bad\n");
        throw 1;
    }
};
struct Two {
    A a;
    Bad b;
    A c;
    Two() : a(1), c(3)
    {
    }
    ~Two() noexcept(false)
    {
        P("~Two\n");
    }
};

int use(const A &a, int k)
{
    if (k == 0)
        throw a;
    return a.n + k;
}
int cond(int k)
{
    return k == 1   ? A(11).n
           : k == 2 ? use(A(12), 0)
                    : (k == 3 && use(A(13), 2));
}
template <class T> struct V {
    T *p;
    V(int n) : p(new T[n])
    {
    }
    ~V()
    {
        delete[] p;
    }
};
struct Ctr {
    static int live;
    Ctr()
    {
        if (live == 4)
            throw 9L;
        live++;
    }
    ~Ctr()
    {
        live--;
    }
};
int Ctr::live;
int sw(int k)
{
    for (int i = 0; i < 5; i++) {
        A a(i);
        try {
            if (i == k)
                break;
            if (i < k)
                continue;
            throw i;
        } catch (int e) {
            if (e == 2)
                return e;
        }
    }
    return -1;
}
void byptr()
{
    static int x = 5;
    try {
        throw &x;
    } catch (const int *p) {
        P("ptr %d\n", *p);
    }
    try {
        throw &x;
    } catch (const int *const &p) {
        P("cref %d\n", *p);
    }
}
struct Base {
    int b;
    Base() : b(1)
    {
    }
    virtual int f()
    {
        return b;
    }
    virtual ~Base()
    {
    }
};
struct Der : Base {
    int f()
    {
        return 2;
    }
};
void f3()
{
    try {
        throw Der();
    } catch (Base &b) {
        P("ref %d\n", b.f());
    }
}
void nest()
{
    try {
        A a(60);
        try {
            A b(61);
            throw 1;
        } catch (long) {
            P("no\n");
        }
    } catch (int) {
        try {
            throw;
        } catch (int &i) {
            i = 8;
            P("inner\n");
        }
    }
}
struct N {
    void *operator new(decltype(sizeof 0), void *q, int) noexcept
    {
        return q;
    }
    int v = 3;
};
int main()
{
    try {
        Two t;
    } catch (int i) {
        P("two %d\n", i);
    }
    P("%d\n", cond(1));
    P("%d\n", cond(3));
    P("%d\n", cond(4));
    try {
        cond(2);
    } catch (const A &a) {
        P("c %d\n", a.n);
    }
    try {
        A a = A(70);
        throw a;
    } catch (A a) {
        P("v %d\n", a.n);
    }
    try {
        V<Ctr> v(3);
        P("live %d\n", Ctr::live);
        V<Ctr> w(3);
    } catch (long l) {
        P("long %d live %d\n", (int)l, Ctr::live);
    }
    P("sw %d\n", sw(0));
    P("sw %d\n", sw(3));
    P("sw %d\n", sw(-1));
    byptr();
    f3();
    nest();
    char buf[16];
    P("%d\n", (new (buf, 1) N)->v);
    P("%d\n", (new (0, 1) N) == 0);
    int (*p)[3] = new int[2][3]();
    P("%d\n", p[1][2]);
    delete[] p;
    V<A *> va(2);
    try {
        try {
            A a(80);
            throw 1;
        } catch (...) {
            A b(81);
            throw 2.0;
        }
    } catch (double) {
        P("dbl\n");
    }
    typedef int I;
    int q = 4;
    q.~I();
    A *pa = new A(90);
    pa->~A();
    ::operator delete(pa);
}
