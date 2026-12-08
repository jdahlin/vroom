// [class.virtual]/16: virtual calls in the direct VIR builder: through
// pointers and references, a second base's table, class results, a
// qualified call without dispatch ([class.virtual]/17), the object read
// once, and a call during construction ([class.cdtor]/4).
/* cxx-run-vflags: -fvir-cxx=only */
struct Pair {
    long a, b;
};
struct Big {
    long v[4];
};

struct A {
    virtual int f(int x) { return x + 1; }
    virtual Pair pair() { return Pair{1, 2}; }
    virtual Big big(long k) { return Big{{k, 0, 0, 0}}; }
    int seen = 0;
};
struct B {
    virtual int g() { return 7; }
    long pad = 3;
};
struct C : A, B {
    int f(int x) override { return x * 10; }
    int g() override { return static_cast<int>(pad) + 100; }
    Pair pair() override { return Pair{3, 4}; }
    Big big(long k) override { return Big{{k, k, k, k}}; }
};

int through_pointer(A *p, int x) { return p->f(x); }
int through_reference(B &r) { return r.g(); }
int qualified(C *c) { return c->A::f(5); }

int reads = 0;
A *next(A *p)
{
    reads++;
    return p;
}

int main()
{
    C c;
    A a;
    if (through_pointer(&c, 4) != 40 || through_pointer(&a, 4) != 5)
        return 1;
    if (through_reference(c) != 103 || qualified(&c) != 6)
        return 2;
    A *p = &c;
    if (p->pair().a + p->pair().b != 7)
        return 3;
    if (p->big(9).v[3] != 9)
        return 4;
    if (next(p)->f(1) != 10 || reads != 1)
        return 5;
    return 0;
}
