/* cxx-run-flags: -std=c++23 -Wno-unused-value */
// [basic.life]/1, P2280R4: a reference named in its own initializer is bound to
// nothing yet; clang takes a static one discarded there for no use of it.
int y;
constexpr int &rr = (rr, y);
static_assert(&rr == &y, "");
constexpr int bound(int k)
{
    int &x = y;
    int &z = (x, x);
    return &z == &y ? k : -1;
}
static_assert(bound(2) == 2, "");

int main(int argc, char **)
{
    rr = argc;
    return bound(y) - 1;
}
