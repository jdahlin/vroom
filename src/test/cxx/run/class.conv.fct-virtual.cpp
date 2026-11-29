/* [class.conv.fct], [class.virtual]/2: virtual conversion functions are
   overridden by the conversion function to the same type only */
struct B {
    virtual operator int() const { return 1; }
    virtual operator long() const { return 10; }
    virtual explicit operator bool() const { return false; }
};
struct D : B {
    operator int() const override { return 2; }
    explicit operator bool() const override { return true; }
};
struct E : D {
    operator long() const override { return 30; }
};
struct A {
    virtual operator const char *() const = 0;
};
struct C : A {
    operator const char *() const override { return "c"; }
};
static int as_int(const B &b) { return b; }
static long as_long(const B &b) { return b; }
static bool truth(const B &b)
{
    if (b)
        return true;
    return false;
}
static char first(const A &a)
{
    const char *p = a;
    return p[0];
}
int main()
{
    B b;
    D d;
    E e;
    C c;
    if (as_int(b) != 1 || as_int(d) != 2 || as_int(e) != 2)
        return 1;
    if (as_long(b) != 10 || as_long(d) != 10 || as_long(e) != 30)
        return 2;
    if (truth(b) || !truth(d) || !truth(e))
        return 3;
    const B &r = e;
    if (static_cast<int>(r) + (int)r != 4)
        return 4;
    if (first(c) != 'c')
        return 6;
    const D &dr = e;
    int v = dr;
    long w = dr;
    if (v != 2 || w != 30)
        return 7;
    return 0;
}
