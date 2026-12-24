/* cxx-run-flags: -std=c++20 */
// [expr.prim.lambda.capture]/6: an init-capture's initializer is outside the
// lambda: its names are the enclosing lambda's, not this one's captures.
struct S {
    int m = 3;
    int f()
    {
        auto l = [this, mo = m] { return m + mo; };
        return l();
    }
};

int main()
{
    int x = 1, y = 2;
    auto outer = [&] {
        auto inner = [x, y = x + y]() mutable {
            x += 10;
            return x + y;
        };
        return inner() + x;
    };
    if (outer() != 15)
        return 1;
    return S().f() != 6;
}
