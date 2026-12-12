// [class.copy.ctor]/11, [meta.unary.prop]: a mutable member is copied from
// a non-const object, so its class's A(A&) constructor, which the const one
// would outrank for an ordinary member, makes the containing class
// non-trivial.
struct A {
    A() = default;
    A(const A &) = default;
    A(A &) {}
};
struct Ordinary {
    A a;
};
struct Mutable {
    mutable A a;
};
struct MutableArray {
    mutable A a[2];
};
static_assert(__is_trivially_copyable(Ordinary), "ordinary member");
static_assert(!__is_trivially_copyable(Mutable), "mutable member");
static_assert(!__is_trivially_copyable(MutableArray), "mutable array");
static_assert(!__is_trivial(Mutable), "trivial");
int main() { return 0; }
