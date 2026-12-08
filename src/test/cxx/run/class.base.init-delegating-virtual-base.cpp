/* cxx-run-flags: -fexceptions */
// [class.base.init]/6, /13: a delegating constructor of a class with virtual
// bases, run as a base subobject's, delegates to the base object variant:
// the virtual base is initialized once, by the most derived class; and
// [except.ctor]/4 its body's throw destroys the delegated-to subobject alone
struct V {
    static int made, destroyed;
    int v;
    V() : v(1) { made++; }
    V(int x) : v(x) { made++; }
    ~V() { destroyed++; }
};
int V::made, V::destroyed;
static int d_destroyed;
struct D : virtual V {
    D(int x) : V(x) {}
    D() : D(7) {}
    D(bool) : D(8) { throw 3; }
    ~D() { d_destroyed++; }
};
struct E : D {
    E() {}
};
struct F : D {
    F() : D(true) {}
};
int main()
{
    {
        D d;
        if (d.v != 7 || V::made != 1)
            return 1;
    }
    {
        E e;
        if (e.v != 1 || V::made != 2)
            return 2;
    }
    if (V::destroyed != 2 || d_destroyed != 2)
        return 3;
    try {
        F f;
        return 4;
    } catch (int) {
    }
    if (V::made != 3 || V::destroyed != 3 || d_destroyed != 3)
        return 5;
    return 0;
}
