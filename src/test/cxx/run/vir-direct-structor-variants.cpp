/* cxx-run-vflags: -fvir-cxx=only */
// [abi:mangling-special-ctor-dtor], [abi:vtable-ctor-vtt]: the complete and
// base object constructors and destructors of classes with virtual bases,
// built straight to VIR: each virtual base constructed and destroyed once,
// virtual calls during construction and destruction going to the class
// under construction (construction vtables), virtual bases found through
// them, and delegation
static unsigned long long trace;
static void note(int n)
{
    trace = trace * 31 + n;
}

struct V {
    int v = 1;
    V() { note(f()); }
    V(int x) : v(x) { note(f()); }
    virtual int f() { return 2; }
    virtual ~V() { note(f() + 1); }
};
struct Member {
    int m = 5;
    ~Member() { note(m); }
};
struct A : virtual V {
    int a = 3;
    Member array[2];
    A() : V(10) { note(f() + v); }
    int f() override { return 4 + a; }
    ~A() override;
};
A::~A()
{
    note(f() + v);
}
struct B : virtual V {
    int b = 6;
    B() { note(f() + v); }
    B(int x) : B() { note(x); }
    B(const char *) : B(11) { note(v); }
    ~B() override { note(b + v); }
};
struct C : A, B {
    int c = 8;
    C() : V(20), B("x")
    {
        V *base = this;
        note(base->f() + v);
    }
    int f() override { return 9 + c; }
    ~C() override { note(f() + v); }
};
struct D : C {
    D() : V(30) { note(v); }
};

// a virtual base that has virtual bases of its own (a virtual VTT)
struct P : virtual A {
    P() : V(40) { note(v + a); }
};
struct Q : P {
    Q() : V(41) { note(v + a); }
};

template <class T> static unsigned long long run()
{
    trace = 0;
    {
        T t;
        V &v = t;
        note(v.f() + v.v);
    }
    return trace;
}

int main()
{
    // (clang's values)
    if (run<A>() != 2277914196ULL)
        return 1;
    if (run<B>() != 1939518ULL)
        return 2;
    if (run<C>() != 2279695211646581539ULL)
        return 3;
    if (run<D>() != 5014560615084563555ULL)
        return 4;
    if (run<P>() != 98013765349ULL)
        return 5;
    if (run<Q>() != 3066743160757ULL)
        return 6;
    return 0;
}
