/* cxx-unsupported: dump */
/* [except.spec]/6.2: an assignment defaulted with a throwing specification
   written is not one that noexcept may answer from the implicit operator */
struct A {
    int n;
    A &operator=(const A &) noexcept(false) = default;
};
extern A a, b;
constexpr bool copies = noexcept(a = b);
struct B {
    int n;
    B &operator=(B &&) noexcept(false) = default;
};
constexpr bool moves = noexcept(B() = B());
