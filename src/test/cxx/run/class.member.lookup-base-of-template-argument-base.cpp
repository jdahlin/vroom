/* [class.member.lookup]: the member found through a base that is a
   specialization (IR<0, Wrapper<State, Abstract>, Attribute>) whose base is
   a template parameter, itself a specialization whose bases are its
   parameters: the parser searches the arguments of that argument too, so
   Attribute::initialize(a); is a call, not a declaration of a (LLVM's
   AttributorAttributes.cpp, AANoUnwind::initialize(A)) */
int calls;
struct Abstract {
    virtual void initialize(int a)
    {
        calls += a;
    }
};
struct State {
    int bits = 0;
};
template <class S, class B, class... Ts> struct Wrapper : B, S {};
template <int K, class B, class T> struct IR : B {
    int kind() const
    {
        return K;
    }
};
struct Attribute : IR<3, Wrapper<State, Abstract>, Attribute> {};
struct Impl : Attribute {
    void initialize(int a) override
    {
        Attribute::initialize(a);
        calls += 100;
    }
};
int main()
{
    Impl impl;
    Abstract &base = impl;
    base.initialize(5);
    if (calls != 105 || impl.kind() != 3)
        return 1;
    return 0;
}
