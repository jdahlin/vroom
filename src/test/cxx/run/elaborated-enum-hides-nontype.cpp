/* [basic.lookup.elab]/2: unqualified lookup for an elaborated-enum-specifier
   ignores non-type names (functions, variables) that have been declared. */

struct Base {
    enum Type { A = 1, B = 2 };
    virtual ~Base() = default;
    virtual enum Type Type() const = 0;
};

struct Derived : Base {
    enum Type Type() const override { return B; }
};

enum Color { Red = 10, Green = 20 };

static int local_shadow()
{
    int Color = 99;
    enum Color c = Green;
    return Color + static_cast<int>(c);
}

int main()
{
    Derived d;
    Base &b = d;
    if (b.Type() != Base::B)
        return 1;
    if (local_shadow() != 119)
        return 2;
    return 0;
}
