/* cxx-run-flags: -std=c++2c */
// [expr.const]/5.18 (C++26): placement new into a variable, a member and
// an element of a local array in a constant evaluation.
void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }

struct M {
    int a;
    float f;
};
consteval int placed() {
    int i;
    new (&i) int(5);
    M m;
    new (&m.a) int(3);
    int arr[2];
    new (&arr[1]) int(4);
    int next = i + 1;
    new (static_cast<void *>(&i)) int(next);
    return i + m.a + arr[1];
}
static_assert(placed() == 13);

struct mut {
    mutable int n{10};
};
constexpr int mutable_member() {
    const mut s;
    new (const_cast<int *>(&s.n)) int(12);
    return s.n;
}
static_assert(mutable_member() == 12);

// the storage's object ends before the new one is initialized
consteval bool reads_own_storage() {
    int i = 1;
    new (&i) int(2);
    return i == 2;
}
static_assert(reads_own_storage());

int main() {
    constexpr int v = placed();
    int i = 0;
    new (&i) int(v);
    return i != 13;
}
