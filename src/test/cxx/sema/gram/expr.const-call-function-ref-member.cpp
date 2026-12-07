// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.call]/1: calling a function through a data member of function
// reference type in a constant expression.

constexpr int f() { return 42; }

struct S {
    int (&f_ref)() = f;
};

constexpr int test()
{
    S s{};
    return (s.f_ref)();
}

static_assert(test() == 42, "");
