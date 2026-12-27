// cxx-run-flags: -std=c++23
// [class.pre]/2, [basic.lookup.qual]: a base class named by its
// injected-class-name after a specialization that derives from its argument,
// or a typedef-name of one (LibreOffice's dialogcontrol.hxx)
extern "C" int printf(const char *, ...);

namespace helper {
template <class Base, class Interface> struct Helper : Base, Interface {};
} // namespace helper
struct Interface {
    virtual void set(const int &) = 0;
    virtual int get() = 0;
};
struct Container {
    int held = 0;
    void set(const int &n) { held = n; }
    int get() { return held; }
};
typedef helper::Helper<Container, Interface> Typedef;
using Alias = helper::Helper<Container, Interface>;

struct A : Typedef {
    void set(const int &p) override { Typedef::Container::set(p); }
    int get() override { return Typedef::Container::get(); }
};
struct B : Alias {
    void set(const int &p) override;
    int get() override { return Alias::Container::get() + 1; }
};
void B::set(const int &p) { Alias::Container::set(p); }
struct C : helper::Helper<Container, Interface> {
    void set(const int &p) override
    {
        helper::Helper<Container, Interface>::Container::set(p);
    }
    int get() override { return Container::get() + 2; }
};

int main()
{
    A a;
    B b;
    C c;
    Interface *all[] = {&a, &b, &c};
    for (Interface *i : all) {
        i->set(5);
        printf("%d\n", i->get());
    }
}
