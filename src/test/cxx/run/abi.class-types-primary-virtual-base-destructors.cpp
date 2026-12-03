// [abi:class-types] I: a nearly empty virtual base as primary base, with
// virtual destructors: deleting through the virtual base.
static int destroyed;
struct A {
    virtual ~A() { destroyed += 1; }
    virtual int f() { return 1; }
};
struct B : virtual A {
    int b = 20;
    ~B() override { destroyed += 10; }
    int f() override { return 2 + b; }
};

int main()
{
    A *a = new B;
    if (a->f() != 22)
        return 1;
    delete a;
    if (destroyed != 11)
        return 2;
    destroyed = 0;
    {
        B b;
        if (b.f() != 22)
            return 3;
    }
    if (destroyed != 11)
        return 4;
    return 0;
}
