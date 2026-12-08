/* cxx-run-vflags: -fvir-cxx=only */
// [expr.const]/13: an immediate constructor of a class with a non-trivial
// destructor (or virtual functions) has no definition at run time: the
// object holds the value its evaluation made, as a variable and as a
// mem-initializer's member, and is destroyed as usual
int destroyed;
struct I {
    int v;
    consteval I() : v(5) {}
    consteval I(int x) : v(x) {}
    ~I() { destroyed++; }
};
struct O {
    int pad = 1;
    I i;
    O() : i() {}
};
int run_polymorphic();
int main() {
    int r = 0;
    {
        I a;
        I b(9);
        O o;
        r = a.v + b.v + o.i.v;
    }
    if (r != 19 || destroyed != 3)
        return 1;
    return run_polymorphic();
}
struct P {
    int v;
    consteval P(int x) : v(x) {}
    virtual int get() const { return v; }
    virtual ~P() {}
};
struct Q : P { consteval Q() : P(4) {} int get() const override { return v * 10; } };
int call(const P &p) { return p.get(); }
int run_polymorphic() {
    P p(3);
    Q q;
    if (call(p) + call(q) != 43)
        return 2;
    return 0;
}
