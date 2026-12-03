// [namespace.udecl]/1, [class.derived]/1: functions using-declarations bring
// from two bases form one set; the function chosen is called on its own
// base subobject (B is not C's primary base), virtual or not (LLVM's
// ObjectLinkingLayer: using LinkGraphLinkingLayer::add; using
// ObjectLayer::add).
struct A {
    virtual ~A() {}
    virtual int add(int x) { return x + 1; }
    int add(long x) { return add(static_cast<int>(x)) * 10; }
};

struct B {
    int i = 7;
    virtual ~B() {}
    virtual int add(const char *) { return 100 + i; }
    int add(double) { return 200 + i; }
    virtual int emit(int) { return 5 + i; }
};

struct C : A, B {
    using B::add;
    using B::emit;
    using A::add;
    int add(int x) override { return x + 2; }
    int inside() { return add("y") + add(1.5); }
};

struct D : C {
    int add(const char *) override { return 300 + i; }
};

int main() {
    C c;
    A &a = c;
    if (c.add(1) != 3)
        return 1;
    if (c.add(1L) != 30)
        return 2;
    if (c.add("x") != 107)
        return 3;
    if (a.add(1) != 3)
        return 4;
    if (c.emit(0) != 12)
        return 5;
    if (c.add(2.5) != 207)
        return 6;
    if (c.inside() != 314)
        return 7;
    C *p = &c;
    if (p->add("z") != 107)
        return 8;
    D d;
    C &dc = d;
    if (dc.add("w") != 307)
        return 9;
    return 0;
}
