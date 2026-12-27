/* [class.virtual]/8, [abi:vtable-components]: whether Middle::self has a slot of its own is known when Outer has a
   layout; a class derived from Middle, and not nested itself, numbers its functions after that */
template <class T> struct Derived : T {
    int second() override { return 3; }
    virtual int fourth() { return 4; }
};
template <class T> struct Plain : T {};
template <class T> struct Twice : Plain<T> {
    virtual int fifth() { return 5; }
};
struct First {
    long a = 1;
};
struct Second {
    long b = 2;
};
struct Outer : First, Second {
    struct Base {
        virtual Second *self() { return nullptr; }
        virtual int second() { return 1; }
    };
    struct Middle : Base {
        Outer *outer = nullptr;
        Outer *self() override { return outer; }
        virtual int third() { return 2; }
    };
    Derived<Middle> derived;
    Twice<Middle> twice;
};
struct Bare : First, Second {
    struct Base {
        virtual Second *self() { return nullptr; }
    };
    struct Middle : Base {
        Bare *outer = nullptr;
        Bare *self() override { return outer; }
    };
    Plain<Middle> plain;
};
[[gnu::noinline]] int asked(Outer::Middle *middle, Outer *outer)
{
    middle->outer = outer;
    Outer::Base *base = middle;
    if (middle->self() != outer || base->self() != outer || base->self()->b != 2)
        return -1;
    return base->second() * 10 + middle->third();
}
[[gnu::noinline]] int last(Derived<Outer::Middle> *derived, Twice<Outer::Middle> *twice)
{
    return derived->fourth() * 10 + twice->fifth();
}
[[gnu::noinline]] bool plain(Bare::Base *base, Bare *outer)
{
    return base->self() == outer;
}
int main()
{
    Outer outer;
    if (asked(&outer.derived, &outer) != 32 || asked(&outer.twice, &outer) != 12)
        return 1;
    if (last(&outer.derived, &outer.twice) != 45)
        return 2;
    Bare bare;
    bare.plain.outer = &bare;
    if (!plain(&bare.plain, &bare))
        return 3;
    return 0;
}
