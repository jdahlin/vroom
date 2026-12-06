// [expr.ref]/6.1, [expr.context]/2: the object expression of a static
// member is evaluated but nothing of it is read, so a pointer to an object
// whose lifetime ended is fine in a constant expression (clang accepts it).
struct S {
    int a = 1;
    static constexpr int k = 42;
    static constexpr int f(int n) { return n * 2; }
};
constexpr S *out_of_lifetime(S s) { return &s; }
static_assert(out_of_lifetime({})->k == 42, "");
static_assert(out_of_lifetime({})->f(3) == 6, "");
constexpr int both = out_of_lifetime({})->k + out_of_lifetime({})->f(4);

int main()
{
    if (both != 50)
        return 1;
    return 0;
}
