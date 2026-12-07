// RUN: %clang_cc1 -std=c++14 -fsyntax-only -verify %s
// expected-no-diagnostics
constexpr bool f() {
    const int *p = nullptr;
    { int a = 1; p = &a; }
    int b = 2;
    return p != &b;
}
static_assert(f(), "");
