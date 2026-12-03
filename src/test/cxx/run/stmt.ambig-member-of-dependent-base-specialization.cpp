// [stmt.ambig], [temp.res]/4: Alias::name(x); as a statement, where Alias
// is a specialization of a class template derived from its parameter and
// name is that parameter's member (LLVM's Base::initialize(A) in
// AANoUndefReturned): an expression, not a declaration.
struct Abstract {
    int value = 0;
    virtual void initialize(int a) { value += a; }
    virtual ~Abstract() {}
};

struct Impl : Abstract {};

template <typename AAType, typename BaseType>
struct Returned : BaseType {
    int update() { return 10; }
};

struct Leaf final : Returned<Abstract, Impl> {
    using Base = Returned<Abstract, Impl>;
    void initialize(int a) override
    {
        Base::initialize(a);
        Base::initialize(a);
    }
    int f() { return Base::update(); }
};

int main()
{
    Leaf l;
    l.initialize(2);
    if (l.value != 4)
        return 1;
    if (l.f() != 10)
        return 2;
    return 0;
}
