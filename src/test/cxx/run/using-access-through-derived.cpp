// [namespace.udecl]/19, [class.access.base]/5: a using-declaration in a class
// that inherits protectedly makes the member public there; a class derived
// publicly from it names the member without error (V8's OptionalOpIndex).
struct Base {
    bool valid() const { return value != 0; }
    int value = 0;
};
struct Optional : protected Base {
  public:
    using Base::valid;
    using Base::Base;
    explicit Optional(int v) { value = v; }
};
struct Derived : public Optional {
    using Optional::Optional;
};

int main()
{
    Derived d(3);
    if (!d.valid())
        return 1;
    Derived e(0);
    if (e.valid())
        return 2;
    return 0;
}
