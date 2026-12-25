/* cxx-run-requires: os!=windows */
// [abi:class-types] I: the primary base is chosen among the base classes
// only: a data member of class B (with A as its primary virtual base) does
// not make A an indirect primary base of D, so A, the first virtual base,
// stays D's primary base.
struct A {
    virtual void f() {}
};
struct E {
    virtual void g() {}
};
struct B : virtual A {};
struct D : virtual A, virtual E {
    B member;
};
int main()
{
    D d;
    A *a = &d;
    if (static_cast<void *>(a) != static_cast<void *>(&d))
        return 1;
    return 0;
}
