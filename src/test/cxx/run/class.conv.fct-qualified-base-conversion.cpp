// [class.conv.fct]/1, [class.qual]/1: Base::operator bool() names the base's
// conversion function; a qualified name calls it without virtual dispatch
// ([class.virtual]/16).
struct A {
    int v;
    virtual operator bool() const { return v != 0; }
    operator int() const { return v * 10; }
};
struct B : A {
    int w;
    operator bool() const override { return A::operator bool() || w; }
    int base_int() const { return A::operator int() + 1; }
    bool base_only() const { return this->A::operator bool(); }
};
int main()
{
    B b;
    b.v = 0;
    b.w = 1;
    if (!b || b.base_only())
        return 1;
    b.v = 3;
    b.w = 0;
    if (!b || !b.base_only() || b.base_int() != 31)
        return 2;
    A &a = b;
    b.v = 0;
    b.w = 1;
    if (!a)
        return 3;
    return 0;
}
