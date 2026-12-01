// [expr.const]: calling a captureless constexpr lambda stored in a non-constexpr
// local variable inside a static_assert.

int main()
{
    auto check = [](int x) constexpr { return x == 42; };
    static_assert(check(42));
    return 0;
}
