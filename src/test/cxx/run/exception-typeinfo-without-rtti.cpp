/* cxx-run-flags: -fno-rtti -fexceptions */
// -fno-rtti: the vtable has no type_info pointer, but a thrown or caught
// type's type_info object is still emitted (the unwinder matches by it).
struct Thrown {
    int code;
};
struct Base {
    virtual ~Base() {}
    virtual int f() { return 1; }
};
struct Derived : Base {
    int f() override { return 2; }
};

int thrower(int k)
{
    if (k)
        throw Thrown{k};
    return 0;
}

int main()
{
    Derived d;
    Base &b = d;
    int r = 0;
    try {
        thrower(5);
    } catch (Thrown &t) {
        r = t.code;
    } catch (...) {
        return 1;
    }
    return r == 5 && b.f() == 2 ? 0 : 2;
}
