// [class.mem]/6: a member function's noexcept-specifier is a complete-class
// context: it may name a parameter and a member declared later.
struct A {
    void swap(A &other) noexcept(sizeof(other.later) == 4);
    int later;
};

struct B {
    int f(const B &o) const noexcept(sizeof(o.later) == 8);
    int later;
};

A a;
B b;
static_assert(noexcept(a.swap(a)), "");
static_assert(!noexcept(b.f(b)), "");

int main() { return 0; }
