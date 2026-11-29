// [expr.prim.lambda]: P1169R4 static lambdas (libc++ <string>), and a GNU
// attribute before the lambda-declarator (P2173R1).
// cxx-run-flags: -std=c++23

int twice(int v)
{
    return [] [[__gnu__::__noinline__]] (int x) static { return 2 * x; }(v);
}

template <class T>
T plus_one(T v)
{
    return [](auto x) static { return x + 1; }(v);
}

int main()
{
    if (twice(21) != 42)
        return 1;
    auto f = [](int a, int b) static -> int { return a - b; };
    volatile int nine = 9;
    if (f(nine, 4) != 5)
        return 2;
    if (plus_one(41) != 42 || plus_one(1.5) != 2.5)
        return 3;
    constexpr auto g = [](int a) static constexpr { return a * 3; };
    static_assert(g(2) == 6);
    return 0;
}
