/* [over.ics.rank]/4.4.1, [over.match.best]: `c = d` where d's class D is
   derived from C, and C declares operator=(Base) for a base Base of C: the
   conversion of D to C (the implicit copy or move assignment) is better than
   the conversion to Base, so the implicit assignment is chosen, as for V8's
   Tagged<Object> = Tagged<UnionOf<A, B>>. */
struct Base {
    unsigned long ptr;
};
struct C : Base {
    int tag = 0;
    C() = default;
    explicit C(unsigned long p)
    {
        ptr = p;
        tag = 1;
    }
    C &operator=(Base other)
    {
        ptr = other.ptr;
        tag = 100;
        return *this;
    }
};
struct D : C {
    D() = default;
    explicit D(unsigned long p) : C(p) { tag = 7; }
};

D make()
{
    return D(42);
}

int main()
{
    C c;
    c = make();
    /* the implicit assignment copies the C subobject, tag included */
    if (c.ptr != 42 || c.tag != 7)
        return 1;
    D d(5);
    C e;
    e = d;
    if (e.ptr != 5 || e.tag != 7)
        return 2;
    Base b;
    b.ptr = 9;
    e = b;
    if (e.ptr != 9 || e.tag != 100)
        return 3;
    return 0;
}
