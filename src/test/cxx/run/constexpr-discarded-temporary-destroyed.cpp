// [class.temporary]/4, [expr.comma]/1: a discarded class prvalue whose
// class has a destructor is a temporary destroyed at the end of the
// full-expression, in constant evaluation (a destructor that is not
// constexpr makes it no constant, as clang has it) and at run time.
struct Counter {
    int *p;
    constexpr ~Counter() { ++*p; }
};
constexpr int discard(int k)
{
    int n = 0;
    for (int i = 0; i < k; i++)
        (Counter{&n}, 1);
    (void)Counter{&n};
    return n;
}
static_assert(discard(3) == 4, "");
struct Trivially {
    constexpr Trivially() = default;
    constexpr ~Trivially() noexcept {}
};
static_assert((Trivially{}, true), "");

int main(int argc, char **)
{
    if (discard(argc + 2) != 4)
        return 1;
    return 0;
}
