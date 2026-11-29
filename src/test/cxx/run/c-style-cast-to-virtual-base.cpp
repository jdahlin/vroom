// [expr.cast]/4.2 a C-style cast of a pointer or reference to a derived class
// to a virtual base is a static_cast
extern "C" int printf(const char *, ...);

struct B {
    int b = 1;
};
struct L : virtual B {
    int l = 2;
};
struct R : virtual B {
    int r = 3;
};
struct D : L, R {
    int d = 4;
};

int main()
{
    D x;
    x.b = 7;
    B *p = (B *)&x;
    B &q = (B &)x;
    L *l = &x;
    const B *c = (const B *)l;
    D *none = nullptr;
    printf("%d %d %d %d\n", p->b, q.b, c->b, (B *)none == nullptr);
    return 0;
}
