/* [except.spec]/6.2: an assignment defaulted with a specification of its own */
//% flags -std=c++20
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
int main() { return copies || moves; }
