// [expr.static.cast]/11, [expr.add]/4: a base pointer cast back to the
// derived class of an array element points into the array again
struct Base {
    constexpr Base() {}
    int n = 0;
};
struct Derived : Base {
    constexpr Derived(int k = 0) : m(k) {}
    int m;
};
constexpr Derived a[5] = {1, 2, 3, 4, 5};
constexpr const Base *pb1 = &a[1];
constexpr const Derived *pd1 = static_cast<const Derived *>(pb1);
constexpr const Derived *pd4 = pd1 + 3;
static_assert(pd4 == &a[4], "");
static_assert(pd4->m == 5, "");
constexpr const Derived *pd0 = pd1 - 1;

int two(const Derived *p) { return p[2].m; }

int main() { return pd4->m == 5 && two(pd0) == 3 ? 0 : 1; }
