/* [class.base.init]/12, [temp.inst]/11 with [impl.clang]: an implicit constructor makes a member or base with the
   constructor that its class defaults, and with it that class's own bases, though the class declares other constructors:
   their virtual member functions are instantiated (a link error otherwise) */
struct Interface {
    virtual int value() const = 0;
};
template <int N> struct Base : Interface {
    int value() const override { return N; }
};
template <int N> struct Value : Base<N> {
    Value() = default;
    Value(int) {}
};
template <int N> struct Holder {
    Value<N> held;
};
template <int N> struct Derived : Value<N> {};
template <int N> struct Twice {
    Holder<N> held[2];
};
int get(const Interface &from)
{
    return from.value();
}
static Holder<1> variable;
static Derived<2> derived;
static Twice<3> nested;
int argument(const Holder<4> &from = Holder<4>())
{
    return get(from.held);
}
template <class T> int in_template()
{
    Holder<8> local;
    return get(local.held);
}
int after_template()
{
    Holder<5> local;
    return get(local.held);
}
int allocated()
{
    auto *made = new Holder<6>;
    return get(made->held);
}
struct Constructed {
    Holder<7> held;
    Constructed(int) {}
};
int main()
{
    int sum = get(variable.held) + get(derived) * 10 + get(nested.held[1].held) * 100 + argument() * 1000;
    int more = after_template() + allocated() * 10 + get(Constructed(0).held.held) * 100;
    return sum != 4321 || more != 765 || in_template<int>() != 8;
}
