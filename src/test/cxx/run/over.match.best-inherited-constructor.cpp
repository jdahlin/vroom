/* [over.match.best]/2.7: a constructor of the class is better than an inherited
   one of the same parameter types; [over.match.funcs]/8: an inherited one that
   takes a class between the base and the class is no candidate */
struct Base {
    int made;
    Base() : made(1) {}
    Base(int, int) : made(2) {}
    Base(const Base &) = default;
    Base(struct Derived &&);
};
struct Derived : Base {
    using Base::Base;
    int own = 0;
    Derived() {}
    Derived(int, int, int = 0) { own = 3; }
    Derived(const Derived &) { own = 4; }
};
int main()
{
    Derived a;
    Derived b(1, 2);
    Derived c(static_cast<Derived &&>(b));
    if (a.made != 1 || a.own != 0 || b.own != 3)
        return 1;
    return c.own != 4;
}
