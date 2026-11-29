// A destructor with an empty body and no member to destroy stores no virtual
// table pointer, so it does not name the virtual table of a base
// specialization: with B<int>::f never defined, naming it fails to link.
extern "C" int printf(const char *, ...);

template <class T> struct B {
    virtual ~B() {}
    virtual void f();
};
struct D : B<int> {
    void f() override {}
    ~D();
};
D::~D() {}

struct F final : B<char> {
    void f() override {}
    ~F();
};
F::~F() { printf("not run\n"); }

int main()
{
    printf("linked\n");
}
