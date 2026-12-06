/* cxx-run-flags: -Wno-c99-extensions -Wno-flexible-array-extensions */
// A flexible array member (clang's and GCC's extension) of a constexpr
// object initialized by nothing has no element: the other members are
// usable in constant expressions, its address is a constant.
struct A {
    int x;
    char arr[];
};
constexpr A a = {1};
static_assert(a.x == 1, "");
static_assert(&a.arr != nullptr, "");
constexpr A b[] = {{1}, {2}, {3}};
static_assert(b[2].x == 3, "");

int main(int argc, char **)
{
    const A *p = &b[argc];
    return a.x + p->x - 3;
}
