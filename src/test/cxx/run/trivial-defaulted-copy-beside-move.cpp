// [class.copy.ctor]/11: X(const X&) = default beside a user-provided X(X&&)
// is trivial on its own (no function emitted, the copy is memberwise); a
// class with such a member copies it the same way.
struct M {
    int a;
    double b;
};
struct B {
    int x;
    M m;
    B(int v) : x(v), m{v, 1.5} {}
    B(B &&);
    B(const B &) = default;
};
B::B(B &&o) : x(o.x + 100), m(o.m) {}
struct H {
    B b;
    int y;
};
int copy(const B &b) {
    B c(b);
    return c.x + c.m.a;
}
int move(B &b) {
    B c(static_cast<B &&>(b));
    return c.x;
}
int copy_holder(const H &h) {
    H g(h);
    return g.b.x + g.y;
}
int main() {
    B b(3);
    H h{B(4), 5};
    return copy(b) != 6 || move(b) != 103 || copy_holder(h) != 9 ||
           h.b.x != 104;
}
