// [class.virtual]/8, [except.spec]/8: an overrider that adds noexcept returns
// the same type as the function it overrides, also one of a class type.
struct text {
    text(int v) : value(v) {}
    ~text() {}
    int value;
};
struct base {
    virtual text name() const { return text(1); }
    virtual int number() { return 1; }
};
struct derived final : base {
    text name() const noexcept final { return text(2); }
    int number() noexcept override { return 3; }
};

__attribute__((noinline)) int use(base &b) { return b.name().value * 10 + b.number(); }

int main()
{
    derived d;
    return use(d) == 23 ? 0 : 1;
}
