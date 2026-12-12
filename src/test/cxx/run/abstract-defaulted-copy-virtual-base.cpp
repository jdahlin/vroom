// [special]/7: an abstract class's copy constructor does not copy its virtual
// bases, so a private copy constructor of one is no obstacle (cwg1658).
class A {
    A(const A &);

protected:
    A() {}
};
struct C : virtual A {
    C() {}
    C(const C &) = default;
    virtual void foo() = 0;
};
struct D : C {
    void foo() {}
};
int main()
{
    D d;
    d.foo();
    return 0;
}
