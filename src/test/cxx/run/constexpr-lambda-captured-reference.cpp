/* cxx-run-flags: -std=c++23 */
// [expr.const]/5.12 (P2280R4): an object a lambda captures by reference,
// named in its body, designates an object of unknown origin; calling a
// member function that reads nothing of it is a constant expression
// (clang's GH34365).
int main()
{
    auto f = []() { return 42; };
    int r = [&]() {
        constexpr int x = f();
        return x;
    }();
    if (r != 42)
        return 1;
    return 0;
}
