/* vtest-expect exit=0
   [over.match.best]/2.7, [impl.clang]: a class's own constructor template is
   better than one it inherits where neither template is more specialized,
   whatever the types of their parameters; a better conversion still wins */
struct X {};
struct Value {
    template <class T> Value(T) {}
};
struct Reference {
    template <class T> Reference(T &&) {}
};
struct OwnConst : Value {
    using Value::Value;
    int own = 0;
    template <class T> OwnConst(const T &) : Value(0), own(1) {}
};
struct OwnForwarding : Value {
    using Value::Value;
    int own = 0;
    template <class T> OwnForwarding(T &&) : Value(0), own(1) {}
};
struct OwnValue : Reference {
    using Reference::Reference;
    int own = 0;
    template <class T> OwnValue(T) : Reference(0), own(1) {}
};
struct ConstOfForwarding : Reference {
    using Reference::Reference;
    int own = 0;
    template <class T> ConstOfForwarding(const T &) : Reference(0), own(1) {}
};

/* of an lvalue, a const one and a prvalue: 1, 2 and 4 where it is C's own */
template <class C> int own()
{
    X x;
    const X constant;
    C first(x), second(constant), third(X{});
    return first.own + second.own * 2 + third.own * 4;
}

int main()
{
    if (own<OwnConst>() != 7)
        return 1;
    if (own<OwnForwarding>() != 7)
        return 2;
    if (own<OwnValue>() != 7)
        return 3;
    /* (T && binds an X & and an X && better than const T & does) */
    if (own<ConstOfForwarding>() != 2)
        return 4;
    return 0;
}
