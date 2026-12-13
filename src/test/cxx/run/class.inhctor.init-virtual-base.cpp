// [class.inhctor.init]/1: inheriting constructors with virtual bases: the
// inheriting constructor initializes the virtual bases itself (as a
// defaulted default constructor does), the inherited constructor runs for
// the base subobject; a virtual base named by the using-declaration is
// initialized by the inherited constructor itself.

struct V {
    int v;
    V() : v(1) {}
    V(int x) : v(x) {}
};
struct B : virtual V {
    int b;
    B(int x) : V(x), b(x + 1) {}
    B(int x, int y) : V(y), b(x) {}
};
struct D : B {
    using B::B;
    int d = 7;
};
struct W : virtual B {
    using B::B;
    W() : B(0) {}
};
struct X : W {
    X() : B(7), W() {}
};
struct Y : virtual V {
    using V::V;
    int y = 3;
};
struct Z : Y {
    Z() : V(11) {}
};
struct M : virtual V {
    M(int x) : V(x) {}
};
struct N : M, virtual V {
    using M::M;
};

int main()
{
    D d(5);
    if (d.v != 1 || d.b != 6 || d.d != 7)
        return 1;
    D e(5, 9);
    if (e.v != 1 || e.b != 5 || e.d != 7)
        return 2;
    W w(4);
    if (w.v != 1 || w.b != 5)
        return 3;
    X x;
    if (x.v != 1 || x.b != 8)
        return 4;
    Y y(9);
    if (y.v != 9 || y.y != 3)
        return 5;
    Z z;
    if (z.v != 11 || z.y != 3)
        return 6;
    N n(6);
    if (n.v != 1)
        return 7;
    return 0;
}
