/* cxx-run-flags: -std=c++23 */
// [expr.const]/5.2 (C++23): control flow through the definition of a
// block variable of static or thread storage duration is a constant
// expression only if the variable is usable in constant expressions.
struct C {
    constexpr int f() const { return 42; }
};
constexpr int usable(int k)
{
    static constexpr int a = 3;
    static const int b = 4;
    thread_local constexpr C t;
    static constexpr C s;
    return a + b + t.f() + s.f() + k;
}
static_assert(usable(0) == 91);
constexpr int counted(int n)
{
    if (n) {
        thread_local int calls = 0;
        return ++calls;
    }
    return 0;
}
static_assert(counted(0) == 0);

int main(int argc, char **)
{
    if (usable(argc - 1) != 91 || counted(argc) != 1 || counted(argc) != 2)
        return 1;
    return 0;
}
