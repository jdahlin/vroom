/* [class.temporary]/6.6: a temporary bound to a reference through a cast
   to a reference (static_cast, const_cast, a cast of a cast) persists for
   the lifetime of the reference: its destructor runs as the reference
   dies, not at the end of the full-expression */
int destroyed;
struct A {
    int v;
    ~A() { destroyed++; }
};
struct B {
    int b;
};
struct D : B {
    int d;
};
int main()
{
    {
        const A &r = static_cast<const A &>(A{1});
        if (destroyed != 0 || r.v != 1)
            return 1;
        const A &s = const_cast<const A &>(static_cast<const A &>(A{2}));
        if (destroyed != 0 || s.v != 2)
            return 2;
        A &&t = static_cast<A &&>(A{3});
        if (destroyed != 0 || t.v != 3)
            return 3;
    }
    if (destroyed != 3)
        return 4;
    const B &b = static_cast<const B &>(static_cast<const D &>(D{{11}, 22}));
    if (b.b != 11)
        return 5;
    return 0;
}
