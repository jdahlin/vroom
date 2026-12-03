// [expr.const], [over.match.oper]: an overloaded unary operator of an
// indirect base class, called on a constexpr object of the derived class
// (libc++'s std::optional: *o with operator* in a base of a base).
struct A {
    int v = 5;
    constexpr const int &operator*() const & noexcept { return v; }
    constexpr const int *operator->() const noexcept { return &v; }
};
struct B : A {};
struct C : B {
    constexpr C() {}
};

constexpr C o;
static_assert(*o == 5);
static_assert(*o.operator->() == 5);
static_assert(o.operator*() == 5);
constexpr int x = *o;

int main()
{
    if (x != 5)
        return 1;
    if (*o != 5)
        return 2;
    return 0;
}
