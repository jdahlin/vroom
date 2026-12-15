// [class.union]: an empty union is value-initialized with no member
// active; [expr.const]/5.9: a copy reads no mutable member that holds
// nothing (an empty class or union)
#include <stdio.h>

union A {
    constexpr A() = default;
};
constexpr A a = A();

struct F {
    union U {};
    mutable U u;
    struct X {};
    mutable X x;
    struct Y : X {
        X x;
        U u;
    };
    mutable Y y;
    int n;
};
constexpr F f1 = {};
constexpr F f2 = f1;
static_assert(f2.n == 0, "");

int main()
{
    F f3 = f2;
    printf("%d %zu\n", f3.n, sizeof(F));
    return 0;
}
