/* cxx-run-flags: -std=c++20 */
/* [expr.prim.lambda.capture]/6: an init-capture's initializer is in the
   context of the lambda-expression: a local it names is captured by the
   enclosing lambda, not by the lambda whose init-capture it is (as
   JITLinkGenericTests.cpp's [&] { auto f = [Member = S.Member, ...] ...}) */
struct Config {
    int a = 1;
    int b = 2;
};
struct Stage {
    const char *name;
    int Config::*member;
};
template <class F> int call(F f) { return f(); }

int nested(int s)
{
    auto g = [&]() {
        auto f = [m = s, n = s + 1]() { return m * 10 + n; };
        return f();
    };
    return g();
}

int through_call(const Stage &stage)
{
    int expected = 2;
    return call([&] {
        auto f = [member = stage.member, expected](Config &c) {
            return c.*member == expected;
        };
        Config c;
        return f(c) ? 0 : 1;
    });
}

int by_copy(int s, int t)
{
    auto g = [=]() {
        auto f = [&r = t, m = s]() { return m + r; };
        return f();
    };
    return g();
}

int main()
{
    if (nested(4) != 45)
        return 1;
    Stage stage{"x", &Config::b};
    if (through_call(stage) != 0)
        return 2;
    if (by_copy(3, 4) != 7)
        return 3;
    return 0;
}
