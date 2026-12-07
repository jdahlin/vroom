// RUN: %clang_cc1 -std=c++23 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.const]/5.12 (P2280R4): a local reference variable whose lifetime did
// not begin within the constant evaluation can be used when its referent's
// value is not read (e.g. accessing a static constexpr data member).

template <int V>
struct Test {
    static constexpr int value = V;
};

int f()
{
    Test<124> test;
    auto &test2 = test;
    if constexpr (test2.value > 3) {
        return 1;
    }
    return 0;
}
