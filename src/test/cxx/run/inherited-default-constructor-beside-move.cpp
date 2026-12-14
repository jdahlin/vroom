/* [namespace.udecl]/16: a using-declaration naming a base's constructors
   brings in its default constructor too, which a class with a user-declared
   move constructor (so no implicit default constructor) then has
   (libstdc++'s __uniq_ptr_data) */
struct Base {
    int v = 7;
    Base() = default;
    Base(int x) : v(x) {}
};
struct Derived : Base {
    using Base::Base;
    Derived(Derived &&) = default;
};
struct Holder {
    Derived d;
    Holder() : d() {}
};

int main()
{
    Derived a;
    Derived b{};
    Derived c(3);
    Holder h;
    if (a.v != 7 || b.v != 7 || c.v != 3 || h.d.v != 7)
        return 1;
    return 0;
}
