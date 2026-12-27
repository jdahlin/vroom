// [namespace.udecl]/19, [class.access.base]: a using-declaration's class has
// the member, but the object must still convert to that class: B is a
// private base of C, so D::run cannot call A::f through B
struct A {
    void f(int *) {}
};
struct B : A {
    using A::f;
};
struct C : private B {};
struct D : C {
    void run()
    {
        int x = 0;
        f(&x);
    }
};
