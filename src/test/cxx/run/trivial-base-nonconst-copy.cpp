// cwg683: a base's T& copy constructor beside a trivial const T& one does
// not make the derived class non-trivial.
struct A {
    A() = default;
    A(const A &) = default;
    A(A &) {}
};
struct B : A {};
static_assert(__is_trivial(B));
static_assert(__is_trivially_copyable(B));
static_assert(!__is_trivially_copyable(A));
int main() { return 0; }
