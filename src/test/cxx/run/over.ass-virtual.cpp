/* [over.ass]/3 Example 1: virtual assignment operators.  A call through a
   B* dispatches to D's overriders; D's implicit copy assignment
   D::operator=(const D&) overrides nothing and calls B::operator=(const B&)
   non-virtually ([class.copy.assign]/12), which would otherwise recurse
   into D::operator=(const B&). */
struct B {
    int log = 0;
    virtual int operator=(int v)
    {
        log = 1000 + v;
        return 1;
    }
    virtual B &operator=(const B &)
    {
        log = 2000;
        return *this;
    }
};
struct D : B {
    int extra = 0;
    int operator=(int v) override
    {
        log = 3000 + v;
        return 2;
    }
    D &operator=(const B &) override
    {
        log = 4000;
        return *this;
    }
};
D dobj1;
D dobj2;
B *bptr = &dobj1;
int main()
{
    if (bptr->operator=(99) != 2 || dobj1.log != 3099)
        return 1;
    if ((*bptr = 7) != 2 || dobj1.log != 3007)
        return 2;
    bptr->operator=(dobj2);
    if (dobj1.log != 4000)
        return 3;
    dobj1.log = 0;
    *bptr = dobj2;
    if (dobj1.log != 4000)
        return 4;
    dobj2.extra = 5;
    dobj1 = dobj2; /* implicit D::operator=(const D&): B's, non-virtually */
    if (dobj1.log != 2000 || dobj1.extra != 5)
        return 5;
    B b;
    if ((b = 1) != 1 || b.log != 1001)
        return 6;
    return 0;
}
