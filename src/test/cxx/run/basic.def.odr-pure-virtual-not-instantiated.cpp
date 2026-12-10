// [basic.def.odr]/7: a pure virtual function is odr-used only by a call
// through an explicitly qualified name.  A<int>::f's definition, ill-formed
// for int, is not instantiated by the virtual call in g (nor by the
// vtable); A<Value>::f is, by the qualified call in h.
template <class T>
struct A {
    virtual int f() = 0;
    virtual ~A() {}
    int g() { return f(); }
    int h() { return A::f(); }
};
template <class T>
int A<T>::f()
{
    return T::value;
}

struct B : A<int> {
    int f() override { return 7; }
};

struct Value {
    static constexpr int value = 5;
};
struct C : A<Value> {
    int f() override { return 1; }
};

int main()
{
    B b;
    C c;
    if (b.g() != 7)
        return 1;
    if (c.g() != 1 || c.h() != 5)
        return 2;
    return 0;
}
