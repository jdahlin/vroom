/* [class.virtual]/18: a consteval function overrides a consteval one;
   [impl.clang]: its slot in the virtual table is null */
// std: c++20
struct A {
    virtual consteval int f() const
    {
        return 1;
    }
};
struct B : A {
    consteval int f() const override
    {
        return 2;
    }
};
constexpr B b;
static_assert(b.f() == 2);
B g;
int main()
{
    return 0;
}
