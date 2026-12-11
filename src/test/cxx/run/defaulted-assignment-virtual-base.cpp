/* [class.copy.assign]/12: an assignment operator defaulted after its
   first declaration in a class with a virtual base assigns the direct
   bases, the virtual one too, then the members. */
/* cxx-run-flags: -Wno-c++11-extensions */
struct A {
    int a;
    A &operator=(const A &o)
    {
        a = o.a + 100;
        return *this;
    }
};
struct B : virtual A {
    int b;
    B &operator=(const B &);
};
B &B::operator=(const B &) = default;
struct C : B {
    int c;
};
int main()
{
    B x, y;
    x.a = 1;
    x.b = 2;
    y = x;
    if (y.a != 101 || y.b != 2)
        return 1;
    C p, q;
    p.a = 3;
    p.b = 4;
    p.c = 5;
    q = p;
    if (q.b != 4 || q.c != 5 || q.a < 103)
        return 2;
    return 0;
}
