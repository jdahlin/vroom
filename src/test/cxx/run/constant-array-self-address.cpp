/* cxx-run-flags: -std=c++17 */
// [expr.const]/13: each element of a constant-initialized array whose
// constructor keeps the address of its own member holds its own address.
struct A {
    constexpr A() : p(&p) {}
    void *p;
};
constexpr A a[3];
A b[3];
A nested[2][2];
static_assert(a[0].p == &a[0].p);
static_assert(a[0].p != &a[2].p);

int main()
{
    for (int i = 0; i < 3; i++) {
        if (a[i].p != &a[i].p)
            return 1;
        if (b[i].p != &b[i].p)
            return 2;
    }
    for (int i = 0; i < 4; i++)
        if (nested[i / 2][i % 2].p != &nested[i / 2][i % 2].p)
            return 3;
    return 0;
}
