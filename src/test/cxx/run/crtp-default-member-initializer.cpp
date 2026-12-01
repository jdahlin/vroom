// CRTP base template with a default member initializer that accesses a member
// of the derived class.  Implicitly-declared special members of the base
// specialization must be postponed until the derived class is complete
// ([temp.inst]/4, [class.default.ctor]/4).

struct Holder {
    int v;
    explicit Holder(int x) : v(x) {}
};

struct Data {
    int seed = 32;
};

template <typename Derived>
struct Base {
    Derived &self() { return *static_cast<Derived *>(this); }
    int base_val = 10;
    Holder h{self().get_value()};
};

template <typename Next>
struct Mid : Next {
    Holder m{this->self().get_value() + 1};
};

template <typename T>
struct Trait {
    static constexpr bool value = true;
};

template <typename... Ts>
struct Derived : Data, Mid<Base<Derived<Ts...>>> {
    int get_value() { return this->base_val + this->seed; }
};

int main()
{
    Derived<int> d;
    if (d.h.v != 42)
        return 1;
    if (d.m.v != 43)
        return 2;
    const bool *p = &Trait<Derived<int>>::value;
    if (!*p)
        return 3;
    return 0;
}
