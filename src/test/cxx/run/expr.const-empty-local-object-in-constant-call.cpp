// [expr.const]/5.8: an automatic object of an empty class (a captureless
// lambda) that is not constexpr, named in a constant expression, bound to a
// reference parameter or copied: no value of it is read
// (llvm's STLForwardCompatTest: constexpr auto Res1 =
// transformOptional(Opt1, PlusOne))
template <class F> constexpr int apply(F &&f, int x)
{
    return static_cast<F &&>(f)(x);
}
template <class F> constexpr int by_value(F f, int x) { return f(x); }
struct Empty {};
constexpr int take(const Empty &, int x) { return x; }
constexpr int copy(Empty, int x) { return x; }

int main()
{
    auto plus = [](int x) { return x + 1; };
    constexpr int a = apply(plus, 1);
    constexpr int b = by_value(plus, 2);
    auto twice = [](auto x) { return x * 2; };
    constexpr int c = apply(twice, 3);
    Empty e;
    constexpr int d = take(e, 4);
    constexpr int f = copy(e, 5);
    static_assert(a == 2 && b == 3 && c == 6 && d == 4 && f == 5, "");
    int sum = a + b + c + d + f;
    return sum - 20;
}
