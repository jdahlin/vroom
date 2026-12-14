// A friend of the class whose using-declaration gives a base member its
// (protected) access may name it through a class derived from that one.
struct A {
    int f() { return 1; }
};
struct C;
struct B : A {
protected:
    using A::f;
    friend int g(C &);
};
struct C : B {};
int g(C &c) { return c.f(); }

// A constant reference arm is read through its object, not as a stored value.
constexpr int a = 7;
constexpr const int &r = a;
constexpr int v = false ? a : r;
static_assert(v == 7);

int main()
{
    C c;
    if (g(c) != 1)
        return 1;
    if (v != 7)
        return 1;
    return 0;
}
