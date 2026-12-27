/* cxx-run-flags: -std=c++20 */
/* P1102R2, clang's extension before C++23: a lambda-declarator may leave out
   the parentheses before mutable, noexcept, an attribute or -> */
template <class T> int twice(T x)
{
    auto f = [&] -> T { return x * 2; };
    return f();
}
int main()
{
    int x = 5;
    auto returns = [&] -> long { return x; };
    static_assert(sizeof(returns()) == sizeof(long));
    auto inlined = [&] __attribute__((__always_inline__)) -> const int * {
        return &x;
    };
    auto counts = [x] mutable { return ++x; };
    auto quiet = [=] noexcept { return x; };
    static_assert(noexcept(quiet()) && !noexcept(returns()));
    static_assert([] constexpr { return 3; }() == 3);
    if (returns() != 5 || *inlined() != 5 || quiet() != 5)
        return 1;
    if (counts() != 6 || counts() != 7 || x != 5)
        return 2;
    return twice(4) - 8;
}
